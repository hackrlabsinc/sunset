#include "blob.h"

uint64_t sunset_files_blob_length(uint64_t handle) { return handle ? ((sunset_files_blob_t *)(uintptr_t)handle)->length : 0; }

// Copies the bytes to `out` and frees them.
void sunset_files_blob_take(uint64_t handle, uint8_t *out, size_t length) {
    sunset_files_blob_t *blob = (sunset_files_blob_t *)(uintptr_t)handle;
    if (!blob) return;
    memcpy(out, blob->bytes, length < blob->length ? length : blob->length);
    free(blob);
}

#ifdef __GLIBC__
#include <malloc.h>
#endif

// Gives memory that was freed back to the system, which glibc keeps otherwise.
void sunset_files_trim(void) {
#ifdef __GLIBC__
    malloc_trim(0);
#endif
}
