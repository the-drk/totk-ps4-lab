#include "module_symbols.h"

#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "module symbol contract line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

#define MAX_EXPORTS (LAB_MODULE_SYMBOL_MAX_EXPORTS + 1)
#define MAX_IMPORTS (LAB_MODULE_SYMBOL_MAX_IMPORTS + 1)

static int cleared(const LabModuleResolution *out, size_t count) {
    for (size_t i = 0; i < count; ++i)
        if (out[i].address || out[i].size || out[i].module || out[i].resolved) return 0;
    return 1;
}

int main(void) {
    const LabModuleExport exports[] = {
        {"rt_dispatch", 0x1000, 0x40, 1, LAB_MODULE_SYMBOL_FUNCTION},
        {"g_guest_ram", 0x2000, 0x100, 2, LAB_MODULE_SYMBOL_DATA},
        {"weak_hook", 0x3000, 0x8, 1, LAB_MODULE_SYMBOL_FUNCTION},
    };
    const size_t export_count = sizeof(exports) / sizeof(*exports);
    const LabModuleImport imports[] = {
        {"rt_dispatch", 2, LAB_MODULE_SYMBOL_FUNCTION, false},
        {"g_guest_ram", 1, LAB_MODULE_SYMBOL_DATA, false},
        {"optional_missing", 2, LAB_MODULE_SYMBOL_FUNCTION, true},
        {"weak_hook", 2, LAB_MODULE_SYMBOL_FUNCTION, true},
    };
    const size_t import_count = sizeof(imports) / sizeof(*imports);
    LabModuleResolution out[import_count];
    CHECK(lab_module_symbols_resolve(exports, export_count, imports, import_count,
        out, import_count) == LAB_MODULE_SYMBOL_OK);
    CHECK(out[0].address == 0x1000 && out[0].size == 0x40 && out[0].module == 1
        && out[0].resolved);
    CHECK(out[1].address == 0x2000 && out[1].size == 0x100 && out[1].module == 2
        && out[1].resolved);
    CHECK(!out[2].resolved && !out[2].address && !out[2].size && !out[2].module);
    CHECK(out[3].address == 0x3000 && out[3].module == 1 && out[3].resolved);
    puts("PASS module symbol resolution and unresolved weak import");

    // Missing required import and kind mismatches fail closed.
    const LabModuleImport missing[] = {
        {"missing_symbol", 1, LAB_MODULE_SYMBOL_FUNCTION, false}};
    CHECK(lab_module_symbols_resolve(exports, export_count, missing, 1, out, 1)
        == LAB_MODULE_SYMBOL_MISSING);
    CHECK(cleared(out, 1));
    const LabModuleImport wrong_kind[] = {
        {"g_guest_ram", 1, LAB_MODULE_SYMBOL_FUNCTION, false}};
    CHECK(lab_module_symbols_resolve(exports, export_count, wrong_kind, 1, out, 1)
        == LAB_MODULE_SYMBOL_TYPE_MISMATCH);
    CHECK(cleared(out, 1));
    const LabModuleImport weak_wrong_kind[] = {
        {"g_guest_ram", 1, LAB_MODULE_SYMBOL_FUNCTION, true}};
    CHECK(lab_module_symbols_resolve(exports, export_count, weak_wrong_kind, 1, out, 1)
        == LAB_MODULE_SYMBOL_TYPE_MISMATCH);
    CHECK(cleared(out, 1));
    const LabModuleImport self_import[] = {
        {"rt_dispatch", 1, LAB_MODULE_SYMBOL_FUNCTION, false}};
    CHECK(lab_module_symbols_resolve(exports, export_count, self_import, 1, out, 1)
        == LAB_MODULE_SYMBOL_SELF_IMPORT);
    CHECK(cleared(out, 1));
    puts("PASS module symbol missing, type and self-import refusal");

    // Duplicate exports are rejected even within one module.
    const LabModuleExport duplicate[] = {
        {"dup", 0x1000, 0x10, 1, LAB_MODULE_SYMBOL_FUNCTION},
        {"dup", 0x1010, 0x10, 1, LAB_MODULE_SYMBOL_FUNCTION},
    };
    const LabModuleImport one[] = {
        {"rt_dispatch", 2, LAB_MODULE_SYMBOL_FUNCTION, false},
    };
    CHECK(lab_module_symbols_resolve(duplicate, 2, imports, import_count,
        out, import_count) == LAB_MODULE_SYMBOL_DUPLICATE_EXPORT);
    CHECK(cleared(out, import_count));

    // Invalid bounds and fields are refused without writing output.
    char long_name[LAB_MODULE_SYMBOL_NAME_MAX + 1];
    memset(long_name, 'a', LAB_MODULE_SYMBOL_NAME_MAX);
    long_name[LAB_MODULE_SYMBOL_NAME_MAX] = '\0';
    char max_name[LAB_MODULE_SYMBOL_NAME_MAX];
    memset(max_name, 'b', LAB_MODULE_SYMBOL_NAME_MAX - 1);
    max_name[LAB_MODULE_SYMBOL_NAME_MAX - 1] = '\0';
    const LabModuleExport bad_exports[][2] = {
        {{"", 0x1000, 0x10, 1, LAB_MODULE_SYMBOL_FUNCTION}},
        {{long_name, 0x1000, 0x10, 1, LAB_MODULE_SYMBOL_FUNCTION}},
        {{NULL, 0x1000, 0x10, 1, LAB_MODULE_SYMBOL_FUNCTION}},
        {{"zero_addr", 0, 0x10, 1, LAB_MODULE_SYMBOL_FUNCTION}},
        {{"zero_size", 0x1000, 0, 1, LAB_MODULE_SYMBOL_FUNCTION}},
        {{"overflow", UINTPTR_MAX, 2, 1, LAB_MODULE_SYMBOL_DATA}},
        {{"bad_kind", 0x1000, 0x10, 1, (LabModuleSymbolKind)7}},
    };
    for (size_t i = 0; i < sizeof(bad_exports) / sizeof(bad_exports[0]); ++i) {
        out[0] = (LabModuleResolution){0x55, 0x66, 7, true};
        CHECK(lab_module_symbols_resolve(bad_exports[i], 1, imports, import_count,
            out, import_count) == LAB_MODULE_SYMBOL_INVALID);
        CHECK(cleared(out, import_count));
    }
    const LabModuleExport max_export[] = {
        {max_name, 0x1000, 0x10, 1, LAB_MODULE_SYMBOL_FUNCTION}};
    const LabModuleImport max_import[] = {
        {max_name, 2, LAB_MODULE_SYMBOL_FUNCTION, false}};
    CHECK(lab_module_symbols_resolve(max_export, 1, max_import, 1, out, 1)
        == LAB_MODULE_SYMBOL_OK && out[0].resolved && out[0].address == 0x1000);

    const LabModuleImport bad_imports[][1] = {
        {{"", 2, LAB_MODULE_SYMBOL_FUNCTION, false}},
        {{long_name, 2, LAB_MODULE_SYMBOL_FUNCTION, false}},
        {{NULL, 2, LAB_MODULE_SYMBOL_FUNCTION, false}},
        {{"rt_dispatch", 2, (LabModuleSymbolKind)7, false}},
    };
    for (size_t i = 0; i < sizeof(bad_imports) / sizeof(bad_imports[0]); ++i) {
        out[0] = (LabModuleResolution){0x55, 0x66, 7, true};
        CHECK(lab_module_symbols_resolve(exports, export_count,
            bad_imports[i], 1, out, 1) == LAB_MODULE_SYMBOL_INVALID);
        CHECK(cleared(out, 1));
    }
    CHECK(lab_module_symbols_resolve(NULL, 1, imports, 1, out, 1)
        == LAB_MODULE_SYMBOL_INVALID);
    CHECK(lab_module_symbols_resolve(exports, export_count, NULL, 1, out, 1)
        == LAB_MODULE_SYMBOL_INVALID);
    CHECK(lab_module_symbols_resolve(exports, export_count, one, 1, NULL, 1)
        == LAB_MODULE_SYMBOL_INVALID);
    CHECK(lab_module_symbols_resolve(exports, export_count, one, 1, out, 0)
        == LAB_MODULE_SYMBOL_INVALID);
    LabModuleExport too_many_exports[MAX_EXPORTS];
    LabModuleImport too_many_imports[MAX_IMPORTS];
    for (size_t i = 0; i < MAX_EXPORTS; ++i)
        too_many_exports[i] = (LabModuleExport){"sym", 0x1000, 1, 1,
            LAB_MODULE_SYMBOL_FUNCTION};
    for (size_t i = 0; i < MAX_IMPORTS; ++i)
        too_many_imports[i] = (LabModuleImport){"sym", 2,
            LAB_MODULE_SYMBOL_FUNCTION, false};
    CHECK(lab_module_symbols_resolve(too_many_exports, MAX_EXPORTS, one, 1, out, 1)
        == LAB_MODULE_SYMBOL_INVALID);
    CHECK(lab_module_symbols_resolve(max_export, 1, too_many_imports, MAX_IMPORTS,
        out, import_count) == LAB_MODULE_SYMBOL_INVALID);
    puts("PASS module symbol table bounds, fields and duplicate refusal");

    // A valid table still resolves after failed calls.
    CHECK(lab_module_symbols_resolve(exports, export_count, imports, import_count,
        out, import_count) == LAB_MODULE_SYMBOL_OK);
    CHECK(out[0].address == 0x1000 && out[1].address == 0x2000 && out[3].resolved);
    printf("PASS module symbol contract: exports=%zu imports=%zu resolved=3 "
        "weak_unresolved=1 duplicate=1 missing=1 type=1 self=1 invalid=1\n",
        export_count, import_count);
    return 0;
}
