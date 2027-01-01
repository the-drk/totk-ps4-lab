#ifndef LAB_SPIRV_CACHE_H
#define LAB_SPIRV_CACHE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Hosted model for SPIR-V cache framing and shader source identity. Framing
// checks only the header fields and instruction word-count boundaries, not
// instruction semantics. Source hashing uses 64-bit FNV-1a with a stage tag
// and an optimized-shader tag. This is a synthetic cache-key model, not the
// Vulkan cache format or a SPIR-V validator.
enum {
    LAB_SPIRV_HEADER_WORDS = 5,
    LAB_SPIRV_MAX_WORDS = 16u * 1024u * 1024u / 4u,
    LAB_SPIRV_MAGIC = 0x07230203u,
    LAB_SPIRV_MIN_VERSION = 0x00010000u,
    LAB_SPIRV_MAX_VERSION = 0x00010600u,
};

// Accept a bounded module whose header is valid and whose instruction stream
// is well framed. Never reads past count words.
bool lab_spirv_framed(const uint32_t *words, size_t count);

// Hash a shader source byte range. Stage and optimized flag change the hash.
uint64_t lab_spirv_source_hash(const char *source, size_t length,
    uint32_t stage, bool optimized);

#endif
