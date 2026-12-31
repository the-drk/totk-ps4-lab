#include "module_manifest.h"

#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "module manifest contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

static const char build_id[] = "0123456789abcdef0123456789abcdef";
static const char other_id[] = "fedcba9876543210fedcba9876543210";

int main(void) {
    LabManifest manifest;
    LabModuleSet set;
    LabVersion version = {1, 4, 3};
    uint64_t digest = 0, extra_digest = 0;
    unsigned version_mismatch = 0, build_mismatch = 0, missing = 0;
    unsigned hash = 0, duplicate = 0, invalid = 0, full = 0;

    CHECK(lab_manifest_init(NULL, version, build_id) == LAB_MANIFEST_INVALID);
    CHECK(lab_manifest_init(&manifest, version, "abc") == LAB_MANIFEST_INVALID);
    CHECK(lab_manifest_init(&manifest, version,
        "0123456789ABCDEF0123456789abcdef") == LAB_MANIFEST_INVALID);
    CHECK(lab_manifest_init(&manifest, version,
        "0123456789abcdef0123456789abcdeg") == LAB_MANIFEST_INVALID);
    CHECK(lab_manifest_init(&manifest, (LabVersion){0x10000, 4, 3}, build_id)
        == LAB_MANIFEST_INVALID);
    invalid += 5;
    puts("PASS manifest identity validation");

    CHECK(lab_manifest_init(&manifest, version, build_id) == LAB_MANIFEST_OK);
    CHECK(lab_manifest_add_module(&manifest, "main", 4096, 0x11, true)
        == LAB_MANIFEST_OK);
    CHECK(lab_manifest_add_module(&manifest, "sound", 2048, 0x22, true)
        == LAB_MANIFEST_OK);
    CHECK(lab_manifest_add_module(&manifest, "extra", 1024, 0x33, false)
        == LAB_MANIFEST_OK);
    CHECK(lab_manifest_add_module(&manifest, "main", 4096, 0x11, true)
        == LAB_MANIFEST_DUPLICATE);
    duplicate++;
    CHECK(lab_manifest_add_module(&manifest, "Main", 4096, 0x11, true)
        == LAB_MANIFEST_INVALID);
    CHECK(lab_manifest_add_module(&manifest, "zero", 0, 0x11, true)
        == LAB_MANIFEST_INVALID);
    CHECK(lab_manifest_add_module(&manifest, "nochecksum", 16, 0, true)
        == LAB_MANIFEST_INVALID);
    invalid += 3;
    LabManifest scratch;
    CHECK(lab_manifest_init(&scratch, version, build_id) == LAB_MANIFEST_OK);
    for (unsigned index = 0; index < LAB_MANIFEST_MAX_MODULES; index++) {
        char name[24];
        snprintf(name, sizeof(name), "mod%u", index);
        CHECK(lab_manifest_add_module(&scratch, name, 1024 + index, 0x51 + index, true)
            == LAB_MANIFEST_OK);
    }
    CHECK(lab_manifest_add_module(&scratch, "overflow", 1024, 0x77, true)
        == LAB_MANIFEST_FULL);
    full++;
    puts("PASS manifest module validation and bounds");

    CHECK(lab_module_set_init(&set, version, build_id) == LAB_MANIFEST_OK);
    CHECK(lab_module_set_add(&set, "sound", 2048, 0x22) == LAB_MANIFEST_OK);
    CHECK(lab_module_set_add(&set, "main", 4096, 0x11) == LAB_MANIFEST_OK);
    CHECK(lab_module_set_add(&set, "main", 4096, 0x11) == LAB_MANIFEST_DUPLICATE);
    duplicate++;
    CHECK(lab_module_set_add(&set, "Bad", 4096, 0x11) == LAB_MANIFEST_INVALID);
    invalid++;
    CHECK(lab_manifest_verify(&manifest, &set, &digest) == LAB_MANIFEST_OK);
    CHECK(digest != 0);
    CHECK(lab_manifest_verify(&manifest, &set, NULL) == LAB_MANIFEST_INVALID);
    CHECK(lab_manifest_verify(NULL, &set, &digest) == LAB_MANIFEST_INVALID && digest == 0);
    invalid += 2;
    CHECK(lab_module_set_add(&set, "extra", 1024, 0x33) == LAB_MANIFEST_OK);
    CHECK(lab_manifest_verify(&manifest, &set, &extra_digest) == LAB_MANIFEST_OK);
    CHECK(extra_digest != 0 && extra_digest != digest);
    puts("PASS manifest verification and deterministic digest");

    LabModuleSet wrong;
    CHECK(lab_module_set_init(&wrong, (LabVersion){1, 4, 2}, build_id)
        == LAB_MANIFEST_OK);
    CHECK(lab_manifest_verify(&manifest, &wrong, &digest) == LAB_MANIFEST_VERSION
        && digest == 0);
    version_mismatch++;
    CHECK(lab_module_set_init(&set, version, other_id) == LAB_MANIFEST_OK);
    CHECK(lab_module_set_add(&set, "main", 4096, 0x11) == LAB_MANIFEST_OK);
    CHECK(lab_module_set_add(&set, "sound", 2048, 0x22) == LAB_MANIFEST_OK);
    CHECK(lab_manifest_verify(&manifest, &set, &digest) == LAB_MANIFEST_BUILD);
    build_mismatch++;
    CHECK(lab_module_set_init(&set, version, build_id) == LAB_MANIFEST_OK);
    CHECK(lab_module_set_add(&set, "main", 4096, 0x11) == LAB_MANIFEST_OK);
    CHECK(lab_manifest_verify(&manifest, &set, &digest) == LAB_MANIFEST_MISSING);
    missing++;
    CHECK(lab_module_set_add(&set, "sound", 2048, 0x23) == LAB_MANIFEST_OK);
    CHECK(lab_manifest_verify(&manifest, &set, &digest) == LAB_MANIFEST_HASH);
    hash++;
    CHECK(lab_module_set_init(&set, version, build_id) == LAB_MANIFEST_OK);
    CHECK(lab_module_set_add(&set, "main", 4095, 0x11) == LAB_MANIFEST_OK);
    CHECK(lab_module_set_add(&set, "sound", 2048, 0x22) == LAB_MANIFEST_OK);
    CHECK(lab_manifest_verify(&manifest, &set, &digest) == LAB_MANIFEST_HASH);
    hash++;
    CHECK(lab_module_set_init(&set, version, build_id) == LAB_MANIFEST_OK);
    CHECK(lab_module_set_add(&set, "main", 4096, 0x11) == LAB_MANIFEST_OK);
    CHECK(lab_module_set_add(&set, "sound", 2048, 0x22) == LAB_MANIFEST_OK);
    CHECK(lab_module_set_add(&set, "dlc", 512, 0x44) == LAB_MANIFEST_OK);
    CHECK(lab_manifest_verify(&manifest, &set, &digest) == LAB_MANIFEST_UNEXPECTED);
    puts("PASS manifest version, build, module and checksum rejection");

    printf("PASS module manifest contract: modules=3 missing=%u hash=%u "
        "unexpected=1 version=%u build=%u duplicate=%u invalid=%u full=%u\n",
        missing, hash, version_mismatch, build_mismatch, duplicate, invalid, full);
    return 0;
}
