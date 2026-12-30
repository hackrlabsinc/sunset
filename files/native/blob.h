// Bytes that a library made, until Blood copies them. A handle is a `sunset_files_blob_t *`, or 0.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    size_t length;
    uint8_t bytes[];
} sunset_files_blob_t;

static inline uint64_t blob_from(const void *bytes, size_t length) {
    sunset_files_blob_t *blob = malloc(sizeof *blob + length);
    if (!blob) return 0;
    blob->length = length;
    if (length) memcpy(blob->bytes, bytes, length);
    return (uint64_t)(uintptr_t)blob;
}

// Adds to the end of `*blob`, which may be null. Returns false if memory is out.
static inline bool blob_append(sunset_files_blob_t **blob, size_t *capacity, const void *bytes, size_t length) {
    size_t used = *blob ? (*blob)->length : 0;
    if (!*blob || used + length > *capacity) {
        size_t next = (used + length) * 2 + 65536;
        sunset_files_blob_t *grown = realloc(*blob, sizeof *grown + next);
        if (!grown) return false;
        *blob = grown;
        *capacity = next;
    }
    memcpy((*blob)->bytes + used, bytes, length);
    (*blob)->length = used + length;
    return true;
}
