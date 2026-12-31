#ifndef LAB_MODULE_MANIFEST_H
#define LAB_MODULE_MANIFEST_H

#include <stdbool.h>
#include <stdint.h>

// Hosted model for the M5 version and module-set identity check (B03). It
// compares a synthetic expected manifest with a synthetic loaded module set.
// It is not the private 1.4.3 module set, an image parser or a loader.
enum {
    LAB_MANIFEST_MAX_MODULES = 8,
    LAB_MODULE_NAME_CHARS = 23,
    LAB_BUILD_ID_CHARS = 32,
};

typedef enum {
    LAB_MANIFEST_OK,
    LAB_MANIFEST_INVALID,
    LAB_MANIFEST_DUPLICATE,
    LAB_MANIFEST_FULL,
    LAB_MANIFEST_VERSION,
    LAB_MANIFEST_BUILD,
    LAB_MANIFEST_MISSING,
    LAB_MANIFEST_HASH,
    LAB_MANIFEST_UNEXPECTED,
} LabManifestResult;

typedef struct {
    uint32_t major, minor, patch;
} LabVersion;

typedef struct {
    char name[LAB_MODULE_NAME_CHARS + 1];
    uint64_t size;
    uint64_t checksum;
    bool required;
} LabModuleSpec;

typedef struct {
    LabVersion version;
    char build_id[LAB_BUILD_ID_CHARS + 1];
    uint32_t count;
    LabModuleSpec modules[LAB_MANIFEST_MAX_MODULES];
} LabManifest;

typedef struct {
    char name[LAB_MODULE_NAME_CHARS + 1];
    uint64_t size;
    uint64_t checksum;
} LabModuleImage;

typedef struct {
    LabVersion version;
    char build_id[LAB_BUILD_ID_CHARS + 1];
    uint32_t count;
    LabModuleImage images[LAB_MANIFEST_MAX_MODULES];
} LabModuleSet;

// Build ids are exactly 32 lowercase hexadecimal characters.
LabManifestResult lab_manifest_init(LabManifest *manifest, LabVersion version,
    const char *build_id);
LabManifestResult lab_manifest_add_module(LabManifest *manifest,
    const char *name, uint64_t size, uint64_t checksum, bool required);

LabManifestResult lab_module_set_init(LabModuleSet *set, LabVersion version,
    const char *build_id);
LabManifestResult lab_module_set_add(LabModuleSet *set, const char *name,
    uint64_t size, uint64_t checksum);

// Verify version, build identity, required modules, image sizes and checksums,
// and reject images that are not in the manifest. Optional manifest modules may
// be absent, but a present optional image must match. A digest is returned only
// on success, over the manifest order and names; images may arrive in any order.
LabManifestResult lab_manifest_verify(const LabManifest *manifest,
    const LabModuleSet *set, uint64_t *digest);

#endif
