// Synthetic data only. Executable guest entries remain statically linked.
#include "runtime_kernel16_loader.h"
#include "module_manifest.h"
#include "module_symbols.h"
#include "native_image16.h"
#include "romfs_index.h"
#ifdef LAB_KERNEL_ZSTD
#include "native_zstd16.h"
#include <zstd.h>
#endif
#include <stdlib.h>
#include <string.h>

static LabNativeImage16 *owner;
static const uint8_t *shift;

unsigned lab_kernel16_shift(void) {
    if (!shift) abort();
    return *shift;
}

void lab_kernel16_unload(void) {
    shift = NULL;
    lab_native_image16_free(owner);
    owner = NULL;
}

// One direct RELR entry followed by a pointer and two selectable data bytes.
// The guest bias deliberately differs from the host mapping address.
const char *lab_kernel16_load(const char *fixture) {
    if (owner) abort();
    if (!fixture || !*fixture) fixture = "default";
    const char id[] = "00000000000000000000000000000001";
    const LabVersion version = {1, 0, 0};
    const uint64_t bias = UINT64_C(0x100000000);
    LabVersion observed = version;
    const char *build = id;
    uint64_t relr = 0;
    uint8_t data[10] = {8, 0, 0, 0, 0, 0, 0, 0, 8, 7};
    LabModuleImport request = {"save_shift", 2, LAB_MODULE_SYMBOL_DATA, false};
    uint64_t generation = 1;
    if (!strcmp(fixture, "alternate")) data[0] = 9;
    else if (!strcmp(fixture, "version")) observed.patch++;
    else if (!strcmp(fixture, "build")) build = "00000000000000000000000000000002";
    else if (!strcmp(fixture, "bounds")) data[0] = sizeof(data);
    else if (!strcmp(fixture, "relr")) relr = LAB_VM16_PAGE;
    else if (!strcmp(fixture, "stale")) generation++;
    else if (!strcmp(fixture, "missing")) request.name = "absent";
    else if (!strcmp(fixture, "type")) request.kind = LAB_MODULE_SYMBOL_FUNCTION;
#ifdef LAB_KERNEL_ZSTD
    else if (!strcmp(fixture, "truncated") || !strcmp(fixture, "length")) {
        // Inject the frame fault after building a valid module set.
    }
#endif
    else if (strcmp(fixture, "default") && strcmp(fixture, "hash")) return "fixture";

    LabManifest manifest;
    LabModuleSet set;
    if (lab_manifest_init(&manifest, version, id) ||
        lab_manifest_add_module(&manifest, "pattern", sizeof(data),
            lab_romfs_checksum(data, sizeof(data)), true) ||
        lab_manifest_add_module(&manifest, "relr", sizeof(relr),
            lab_romfs_checksum((const uint8_t *)&relr, sizeof(relr)), true) ||
        lab_module_set_init(&set, observed, build)) return "setup";

    uint8_t backing[sizeof(relr) + sizeof(data)];
    memcpy(backing, &relr, sizeof(relr));
    memcpy(backing + sizeof(relr), data, sizeof(data));
    // Corrupt before indexing so the independent manifest must detect it.
    if (!strcmp(fixture, "hash")) backing[sizeof(relr) + 8] ^= 1;
#ifdef LAB_KERNEL_ZSTD
    uint8_t frame[ZSTD_COMPRESSBOUND(sizeof(backing))];
    size_t bytes = ZSTD_compress(frame, sizeof(frame), backing, sizeof(backing), 1);
    if (ZSTD_isError(bytes) || !bytes) return "encode";
    if (!strcmp(fixture, "truncated")) --bytes;
    size_t decoded = sizeof(backing) + (!strcmp(fixture, "length") ? 1u : 0u);
    LabNativeImage16 *resource = lab_native_zstd16_load(0, frame, bytes, decoded);
    if (!resource) return "decode";
    memcpy(backing, lab_native_image16_base(resource), sizeof(backing));
    lab_native_image16_free(resource);
#endif
    const LabRomfsSourceEntry entries[] = {
        {"lab/relr", 0, sizeof(relr)}, {"lab/pattern", sizeof(relr), sizeof(data)}
    };
    // Never fall back to the source values if a read fails to populate output.
    memset(data, 0, sizeof(data));
    relr = UINT64_MAX;
    LabRomfsIndex index = {0};
    if (lab_romfs_index_build(&index, backing, sizeof(backing), 1, entries, 2)) return "index";
    size_t size;
    for (unsigned i = 0; i < 2; ++i) {
        uint8_t *out = i ? data : (uint8_t *)&relr;
        LabRomfsResult read = lab_romfs_index_read_cached(&index, backing, sizeof(backing),
            generation, entries[i].path, out, entries[i].size, &size);
        if (read == LAB_ROMFS_STALE) return "stale";
        if (read || size != entries[i].size || lab_module_set_add(&set,
                i ? "pattern" : "relr", size, lab_romfs_checksum(out, size))) return "read";
    }
    if (index.cache.hits != 1 || index.cache.prefetched_bytes != sizeof(data)) return "cache";
    uint64_t digest;
    LabManifestResult verified = lab_manifest_verify(&manifest, &set, &digest);
    if (verified == LAB_MANIFEST_VERSION) return "version";
    if (verified == LAB_MANIFEST_BUILD) return "build";
    if (verified == LAB_MANIFEST_HASH) return "hash";
    if (verified || !digest) return "manifest";

    LabNativeImageSegment16 segment = {{0, LAB_VM16_PAGE, LAB_VM16_READ}, data, sizeof(data)};
    LabNativeImage16 *image = lab_native_image16_new_relr(0, LAB_VM16_PAGE, &segment, 1,
        bias, &relr, 1);
    if (!image) return "relr";
    const uint8_t *base = lab_native_image16_base(image);
    uint64_t address;
    memcpy(&address, base, sizeof(address));
    if (address < bias + sizeof(address) || address - bias >= sizeof(data)) {
        lab_native_image16_free(image);
        return "bounds";
    }
    LabModuleExport symbol = {"save_shift", (uintptr_t)(base + (address - bias)),
        1, 1, LAB_MODULE_SYMBOL_DATA};
    LabModuleResolution result;
    LabModuleSymbolResult status = lab_module_symbols_resolve(&symbol, 1, &request, 1, &result, 1);
    if (status || !result.resolved || result.size != 1 || result.module != 1 ||
        result.address != symbol.address || *(const uint8_t *)result.address >= 8 * sizeof(size_t)) {
        lab_native_image16_free(image);
        if (status == LAB_MODULE_SYMBOL_MISSING) return "missing";
        if (status == LAB_MODULE_SYMBOL_TYPE_MISMATCH) return "type";
        return "symbol";
    }
    owner = image;
    shift = (const uint8_t *)result.address;
    return NULL;
}
