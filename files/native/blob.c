#include "blob.h"

uint64_t sunset_files_blob_length(uint64_t handle) { return handle ? ((sunset_files_blob_t *)(uintptr_t)handle)->length : 0; }

// Copies the bytes to `out` and frees them.
void sunset_files_blob_take(uint64_t handle, uint8_t *out, size_t length) {
    sunset_files_blob_t *blob = (sunset_files_blob_t *)(uintptr_t)handle;
    if (!blob) return;
    memcpy(out, blob->bytes, length < blob->length ? length : blob->length);
    free(blob);
}
