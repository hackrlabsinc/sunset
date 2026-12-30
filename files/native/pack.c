// Deflate, through zlib, in pieces that several threads can make and that join into one stream.
#include "blob.h"

#if __has_include(<zlib.h>)
#include <zlib.h>
#if defined(__ELF__)
#pragma comment(lib, "z")
#endif

// Returns a blob without the header and checksum of zlib. Only the last piece ends the stream.
uint64_t sunset_files_pack(const uint8_t *data, size_t length, uint32_t level, uint32_t is_last) {
    z_stream stream = {0};
    if (length > UINT32_MAX / 2 || deflateInit2(&stream, (int)level, Z_DEFLATED, -15, 9, Z_DEFAULT_STRATEGY) != Z_OK) return 0;
    // The end of a piece takes a few bytes more than `deflateBound` says.
    size_t capacity = deflateBound(&stream, (uLong)length) + 64;
    sunset_files_blob_t *blob = malloc(sizeof *blob + capacity);
    int result = Z_MEM_ERROR;
    if (blob) {
        stream.next_in = (Bytef *)data;
        stream.avail_in = (uInt)length;
        stream.next_out = blob->bytes;
        stream.avail_out = (uInt)capacity;
        result = deflate(&stream, is_last ? Z_FINISH : Z_SYNC_FLUSH);
        blob->length = capacity - stream.avail_out;
    }
    deflateEnd(&stream);
    if (result == (is_last ? Z_STREAM_END : Z_OK)) return (uint64_t)(uintptr_t)blob;
    free(blob);
    return 0;
}

#else
uint64_t sunset_files_pack(const uint8_t *data, size_t length, uint32_t level, uint32_t is_last) { return 0; }
#endif
