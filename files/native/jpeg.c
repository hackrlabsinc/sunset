// JPEG, through libjpeg-turbo.
#include "blob.h"

#if __has_include(<turbojpeg.h>)
#include <turbojpeg.h>
#if defined(__ELF__)
#pragma comment(lib, "turbojpeg")
#endif

// Reads the size, and how many inks the file has: 1, 3 or 4. Returns 0 if it isn't a JPEG that
// this can decode.
int32_t sunset_files_jpeg_inspect(const uint8_t *data, size_t length, uint32_t *width, uint32_t *height, uint32_t *colors) {
    tjhandle jpeg = tj3Init(TJINIT_DECOMPRESS);
    if (!jpeg) return 0;
    int ok = tj3DecompressHeader(jpeg, data, length) == 0 && tj3Get(jpeg, TJPARAM_PRECISION) == 8;
    if (ok) {
        int space = tj3Get(jpeg, TJPARAM_COLORSPACE);
        *width = (uint32_t)tj3Get(jpeg, TJPARAM_JPEGWIDTH);
        *height = (uint32_t)tj3Get(jpeg, TJPARAM_JPEGHEIGHT);
        *colors = space == TJCS_CMYK || space == TJCS_YCCK ? 4 : space == TJCS_GRAY ? 1 : 3;
    }
    tj3Destroy(jpeg);
    return ok;
}

// Decodes to four bytes for each pixel: RGBA, or CMYK for files with four inks. A file that ends
// early keeps what was read.
int32_t sunset_files_jpeg_decode(const uint8_t *data, size_t length, uint8_t *out, size_t out_length) {
    tjhandle jpeg = tj3Init(TJINIT_DECOMPRESS);
    if (!jpeg) return 0;
    int ok = tj3DecompressHeader(jpeg, data, length) == 0;
    if (ok) {
        int space = tj3Get(jpeg, TJPARAM_COLORSPACE);
        size_t width = (size_t)tj3Get(jpeg, TJPARAM_JPEGWIDTH), height = (size_t)tj3Get(jpeg, TJPARAM_JPEGHEIGHT);
        ok = out_length >= width * height * 4;
        int format = space == TJCS_CMYK || space == TJCS_YCCK ? TJPF_CMYK : TJPF_RGBA;
        if (ok && tj3Decompress8(jpeg, data, length, out, (int)width * 4, format) != 0) ok = tj3GetErrorCode(jpeg) == TJERR_WARNING;
    }
    tj3Destroy(jpeg);
    return ok;
}

// Encodes RGBA, without alpha. `full_color` keeps colors at full resolution. Returns a blob.
uint64_t sunset_files_jpeg_encode(const uint8_t *pixels, size_t length, uint32_t width, uint32_t height, uint32_t quality, uint32_t is_progressive, uint32_t full_color) {
    if (length < (size_t)width * height * 4 || width > 65500 || height > 65500) return 0;
    tjhandle jpeg = tj3Init(TJINIT_COMPRESS);
    if (!jpeg) return 0;
    tj3Set(jpeg, TJPARAM_QUALITY, (int)quality);
    tj3Set(jpeg, TJPARAM_SUBSAMP, full_color ? TJSAMP_444 : TJSAMP_420);
    tj3Set(jpeg, TJPARAM_OPTIMIZE, 1);
    tj3Set(jpeg, TJPARAM_PROGRESSIVE, is_progressive != 0);
    unsigned char *encoded = nullptr;
    size_t size = 0;
    uint64_t blob = 0;
    if (tj3Compress8(jpeg, pixels, (int)width, 0, (int)height, TJPF_RGBA, &encoded, &size) == 0) blob = blob_from(encoded, size);
    tj3Free(encoded);
    tj3Destroy(jpeg);
    return blob;
}

#else
int32_t sunset_files_jpeg_inspect(const uint8_t *data, size_t length, uint32_t *width, uint32_t *height, uint32_t *colors) { return 0; }
int32_t sunset_files_jpeg_decode(const uint8_t *data, size_t length, uint8_t *out, size_t out_length) { return 0; }
uint64_t sunset_files_jpeg_encode(const uint8_t *pixels, size_t length, uint32_t width, uint32_t height, uint32_t quality, uint32_t is_progressive, uint32_t full_color) { return 0; }
#endif
