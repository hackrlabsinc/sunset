// HEIC, HEIF and AVIF, through libheif. It turns and flips pictures as the file says, so what
// comes out is upright.
#include "blob.h"

#if __has_include(<libheif/heif.h>)
#include <libheif/heif.h>
#if defined(__ELF__)
#pragma comment(lib, "heif")
#endif

typedef struct {
    heif_context *context;
    heif_image_handle *image;
} sunset_files_heif_t;

typedef struct {
    uint32_t width, height;
    uint32_t bits;
    uint32_t has_alpha;
    // As in ITU-T H.273, or 2 for unknown.
    uint32_t primaries, transfer;
} sunset_files_heif_info_t;

static bool is_ok(heif_error error) { return error.code == heif_error_Ok; }

// `data` must outlive the handle.
uint64_t sunset_files_heif_open(const uint8_t *data, size_t length) {
    sunset_files_heif_t *heif = calloc(1, sizeof *heif);
    if (!heif) return 0;
    heif->context = heif_context_alloc();
    if (heif->context && is_ok(heif_context_read_from_memory_without_copy(heif->context, data, length, nullptr))
        && is_ok(heif_context_get_primary_image_handle(heif->context, &heif->image))) return (uint64_t)(uintptr_t)heif;
    heif_context_free(heif->context);
    free(heif);
    return 0;
}

void sunset_files_heif_close(uint64_t handle) {
    sunset_files_heif_t *heif = (sunset_files_heif_t *)(uintptr_t)handle;
    heif_image_handle_release(heif->image);
    heif_context_free(heif->context);
    free(heif);
}

void sunset_files_heif_info(uint64_t handle, sunset_files_heif_info_t *out) {
    const heif_image_handle *image = ((sunset_files_heif_t *)(uintptr_t)handle)->image;
    int bits = heif_image_handle_get_luma_bits_per_pixel(image);
    *out = (sunset_files_heif_info_t){
        (uint32_t)heif_image_handle_get_width(image), (uint32_t)heif_image_handle_get_height(image),
        bits > 0 ? (uint32_t)bits : 8, heif_image_handle_has_alpha_channel(image) != 0, 2, 2,
    };
    heif_color_profile_nclx *nclx = nullptr;
    if (is_ok(heif_image_handle_get_nclx_color_profile(image, &nclx)) && nclx) {
        out->primaries = nclx->color_primaries;
        out->transfer = nclx->transfer_characteristics;
        heif_nclx_color_profile_free(nclx);
    }
}

// Decodes to RGBA with 16 bits each, which reach `(1 << bits) - 1`.
int32_t sunset_files_heif_decode(uint64_t handle, uint16_t *out, size_t length, uint32_t width, uint32_t height) {
    sunset_files_heif_t *heif = (sunset_files_heif_t *)(uintptr_t)handle;
    int bits = heif_image_handle_get_luma_bits_per_pixel(heif->image);
    bool is_deep = bits > 8;
    heif_image *image = nullptr;
    heif_decoding_options *options = heif_decoding_options_alloc();
#if LIBHEIF_HAVE_VERSION(1, 23, 0)
    // Some cameras' files say the wrong range of brightness.
    if (options && options->version >= 9) options->autocorrect_broken_input = 1;
#endif
    heif_error error = heif_decode_image(heif->image, &image, heif_colorspace_RGB, is_deep ? heif_chroma_interleaved_RRGGBBAA_LE : heif_chroma_interleaved_RGBA, options);
    heif_decoding_options_free(options);
    if (!is_ok(error)) return 0;
    size_t stride = 0;
    const uint8_t *plane = heif_image_get_plane_readonly2(image, heif_channel_interleaved, &stride);
    bool fits = plane && length >= (size_t)width * height * 4 && heif_image_get_width(image, heif_channel_interleaved) == (int)width
        && heif_image_get_height(image, heif_channel_interleaved) == (int)height;
    if (fits) {
        for (size_t y = 0; y < height; y++) {
            const uint8_t *line = plane + y * stride;
            uint16_t *to = out + y * width * 4;
            if (is_deep) memcpy(to, line, (size_t)width * 8);
            else for (size_t x = 0; x < (size_t)width * 4; x++) to[x] = line[x];
        }
    }
    heif_image_release(image);
    return fits;
}

// Returns a blob with the color profile, or 0 if the file doesn't have one.
uint64_t sunset_files_heif_profile(uint64_t handle) {
    const heif_image_handle *image = ((sunset_files_heif_t *)(uintptr_t)handle)->image;
    size_t size = heif_image_handle_get_raw_color_profile_size(image);
    void *bytes = size ? malloc(size) : nullptr;
    uint64_t blob = 0;
    if (bytes && is_ok(heif_image_handle_get_raw_color_profile(image, bytes))) blob = blob_from(bytes, size);
    free(bytes);
    return blob;
}

#else
typedef struct { uint32_t words[6]; } sunset_files_heif_info_t;
uint64_t sunset_files_heif_open(const uint8_t *data, size_t length) { return 0; }
void sunset_files_heif_close(uint64_t handle) {}
void sunset_files_heif_info(uint64_t handle, sunset_files_heif_info_t *out) {}
int32_t sunset_files_heif_decode(uint64_t handle, uint16_t *out, size_t length, uint32_t width, uint32_t height) { return 0; }
uint64_t sunset_files_heif_profile(uint64_t handle) { return 0; }
#endif
