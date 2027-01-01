#include "spirv_cache.h"

bool lab_spirv_framed(const uint32_t *words, size_t count) {
    if (!words || count <= LAB_SPIRV_HEADER_WORDS
        || count > LAB_SPIRV_MAX_WORDS)
        return false;
    if (words[0] != LAB_SPIRV_MAGIC || words[3] == 0 || words[4] != 0)
        return false;
    if (words[1] < LAB_SPIRV_MIN_VERSION || words[1] > LAB_SPIRV_MAX_VERSION
        || (words[1] & 0xff0000ffu) != 0)
        return false;
    for (size_t i = LAB_SPIRV_HEADER_WORDS; i < count;) {
        uint32_t length = words[i] >> 16;
        if (length == 0 || length > count - i) return false;
        i += length;
    }
    return true;
}

uint64_t lab_spirv_source_hash(const char *source, size_t length,
    uint32_t stage, bool optimized) {
    uint64_t hash = 0xcbf29ce484222325ull ^ (uint64_t)stage
        ^ 0x0400000000000000ull;
    if (optimized) hash ^= 0x9e3779b97f4a7c15ull;
    for (size_t i = 0; i < length; i++)
        hash = (hash ^ (unsigned char)source[i]) * 0x100000001b3ull;
    return hash;
}
