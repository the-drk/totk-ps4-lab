#include "module_manifest.h"

#include <stddef.h>
#include <string.h>

static bool valid_name(const char *name) {
    if (!name) return false;
    size_t length = strlen(name);
    if (length == 0 || length > LAB_MODULE_NAME_CHARS) return false;
    for (size_t index = 0; index < length; index++) {
        char c = name[index];
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')
            || c == '-' || c == '_' || c == '.') continue;
        return false;
    }
    return true;
}

static bool valid_build_id(const char *id) {
    if (!id || strlen(id) != LAB_BUILD_ID_CHARS) return false;
    for (size_t index = 0; index < LAB_BUILD_ID_CHARS; index++) {
        char c = id[index];
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')) continue;
        return false;
    }
    return true;
}

static bool valid_version(LabVersion version) {
    return version.major <= 0xFFFF && version.minor <= 0xFFFF && version.patch <= 0xFFFF;
}

static uint64_t mix_bytes(uint64_t digest, const void *data, size_t size) {
    const unsigned char *bytes = (const unsigned char *)data;
    for (size_t index = 0; index < size; index++) {
        digest ^= bytes[index];
        digest *= 1099511628211ull;
    }
    return digest;
}

static uint64_t mix_u64(uint64_t digest, uint64_t value) {
    for (unsigned index = 0; index < 8; index++) {
        unsigned char byte = (unsigned char)(value >> (index * 8));
        digest = mix_bytes(digest, &byte, 1);
    }
    return digest;
}

LabManifestResult lab_manifest_init(LabManifest *manifest, LabVersion version,
    const char *build_id) {
    if (!manifest || !valid_version(version) || !valid_build_id(build_id))
        return LAB_MANIFEST_INVALID;
    memset(manifest, 0, sizeof(*manifest));
    manifest->version = version;
    memcpy(manifest->build_id, build_id, LAB_BUILD_ID_CHARS + 1);
    return LAB_MANIFEST_OK;
}

LabManifestResult lab_manifest_add_module(LabManifest *manifest,
    const char *name, uint64_t size, uint64_t checksum, bool required) {
    if (!manifest || !valid_name(name) || size == 0 || checksum == 0)
        return LAB_MANIFEST_INVALID;
    for (uint32_t index = 0; index < manifest->count; index++) {
        if (strcmp(manifest->modules[index].name, name) == 0)
            return LAB_MANIFEST_DUPLICATE;
    }
    if (manifest->count >= LAB_MANIFEST_MAX_MODULES) return LAB_MANIFEST_FULL;
    LabModuleSpec *module = &manifest->modules[manifest->count++];
    memset(module, 0, sizeof(*module));
    memcpy(module->name, name, strlen(name) + 1);
    module->size = size;
    module->checksum = checksum;
    module->required = required;
    return LAB_MANIFEST_OK;
}

LabManifestResult lab_module_set_init(LabModuleSet *set, LabVersion version,
    const char *build_id) {
    if (!set || !valid_version(version) || !valid_build_id(build_id))
        return LAB_MANIFEST_INVALID;
    memset(set, 0, sizeof(*set));
    set->version = version;
    memcpy(set->build_id, build_id, LAB_BUILD_ID_CHARS + 1);
    return LAB_MANIFEST_OK;
}

LabManifestResult lab_module_set_add(LabModuleSet *set, const char *name,
    uint64_t size, uint64_t checksum) {
    if (!set || !valid_name(name) || size == 0 || checksum == 0)
        return LAB_MANIFEST_INVALID;
    for (uint32_t index = 0; index < set->count; index++) {
        if (strcmp(set->images[index].name, name) == 0)
            return LAB_MANIFEST_DUPLICATE;
    }
    if (set->count >= LAB_MANIFEST_MAX_MODULES) return LAB_MANIFEST_FULL;
    LabModuleImage *image = &set->images[set->count++];
    memset(image, 0, sizeof(*image));
    memcpy(image->name, name, strlen(name) + 1);
    image->size = size;
    image->checksum = checksum;
    return LAB_MANIFEST_OK;
}

LabManifestResult lab_manifest_verify(const LabManifest *manifest,
    const LabModuleSet *set, uint64_t *digest) {
    if (digest) *digest = 0;
    if (!manifest || !set || !digest) return LAB_MANIFEST_INVALID;
    if (!valid_version(manifest->version) || !valid_version(set->version)
        || !valid_build_id(manifest->build_id) || !valid_build_id(set->build_id))
        return LAB_MANIFEST_INVALID;
    if (manifest->version.major != set->version.major
        || manifest->version.minor != set->version.minor
        || manifest->version.patch != set->version.patch)
        return LAB_MANIFEST_VERSION;
    if (strcmp(manifest->build_id, set->build_id) != 0)
        return LAB_MANIFEST_BUILD;
    for (uint32_t index = 0; index < manifest->count; index++) {
        const LabModuleSpec *module = &manifest->modules[index];
        const LabModuleImage *match = NULL;
        for (uint32_t candidate = 0; candidate < set->count; candidate++) {
            if (strcmp(set->images[candidate].name, module->name) != 0) continue;
            if (match) return LAB_MANIFEST_DUPLICATE;
            match = &set->images[candidate];
        }
        if (!match) {
            if (module->required) return LAB_MANIFEST_MISSING;
            continue;
        }
        if (match->size != module->size || match->checksum != module->checksum)
            return LAB_MANIFEST_HASH;
    }
    for (uint32_t candidate = 0; candidate < set->count; candidate++) {
        bool known = false;
        for (uint32_t index = 0; index < manifest->count; index++) {
            if (strcmp(manifest->modules[index].name, set->images[candidate].name) == 0) {
                known = true;
                break;
            }
        }
        if (!known) return LAB_MANIFEST_UNEXPECTED;
    }
    uint64_t value = 14695981039346656037ull;
    value = mix_u64(value, manifest->version.major);
    value = mix_u64(value, manifest->version.minor);
    value = mix_u64(value, manifest->version.patch);
    value = mix_bytes(value, manifest->build_id, LAB_BUILD_ID_CHARS);
    value = mix_u64(value, manifest->count);
    for (uint32_t index = 0; index < manifest->count; index++) {
        const LabModuleSpec *module = &manifest->modules[index];
        value = mix_bytes(value, module->name, strlen(module->name) + 1);
        value = mix_u64(value, module->size);
        value = mix_u64(value, module->checksum);
        value = mix_u64(value, module->required ? 1u : 0u);
    }
    *digest = value;
    return LAB_MANIFEST_OK;
}
