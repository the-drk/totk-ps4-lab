#include "module_symbols.h"

#include <string.h>

static bool valid_name(const char *name) {
    if (!name) return false;
    size_t length = strnlen(name, LAB_MODULE_SYMBOL_NAME_MAX);
    return length > 0 && length < LAB_MODULE_SYMBOL_NAME_MAX;
}

static bool valid_export(const LabModuleExport *symbol) {
    if (!valid_name(symbol->name) || !symbol->address || !symbol->size) return false;
    if (symbol->kind != LAB_MODULE_SYMBOL_FUNCTION
        && symbol->kind != LAB_MODULE_SYMBOL_DATA) return false;
    return symbol->size - 1 <= UINTPTR_MAX - symbol->address;
}

static bool valid_import(const LabModuleImport *symbol) {
    if (!valid_name(symbol->name)) return false;
    return symbol->kind == LAB_MODULE_SYMBOL_FUNCTION
        || symbol->kind == LAB_MODULE_SYMBOL_DATA;
}

static void clear_outputs(LabModuleResolution *out, size_t count) {
    if (!out) return;
    for (size_t i = 0; i < count; ++i) out[i] = (LabModuleResolution){0};
}

LabModuleSymbolResult lab_module_symbols_resolve(
    const LabModuleExport *exports, size_t export_count,
    const LabModuleImport *imports, size_t import_count,
    LabModuleResolution *out, size_t out_capacity) {
    if (export_count > LAB_MODULE_SYMBOL_MAX_EXPORTS
        || import_count > LAB_MODULE_SYMBOL_MAX_IMPORTS) return LAB_MODULE_SYMBOL_INVALID;
    if ((export_count && !exports) || (import_count && (!imports || !out
        || out_capacity < import_count))) return LAB_MODULE_SYMBOL_INVALID;
    if (import_count) clear_outputs(out, import_count);

    for (size_t i = 0; i < export_count; ++i) {
        if (!valid_export(&exports[i])) return LAB_MODULE_SYMBOL_INVALID;
        for (size_t j = 0; j < i; ++j)
            if (!strcmp(exports[i].name, exports[j].name))
                return LAB_MODULE_SYMBOL_DUPLICATE_EXPORT;
    }
    for (size_t i = 0; i < import_count; ++i)
        if (!valid_import(&imports[i])) return LAB_MODULE_SYMBOL_INVALID;

    for (size_t i = 0; i < import_count; ++i) {
        const LabModuleExport *match = NULL;
        for (size_t j = 0; j < export_count; ++j)
            if (!strcmp(imports[i].name, exports[j].name)) { match = &exports[j]; break; }
        if (!match) {
            if (imports[i].weak) continue;
            clear_outputs(out, import_count);
            return LAB_MODULE_SYMBOL_MISSING;
        }
        if (match->module == imports[i].module) {
            clear_outputs(out, import_count);
            return LAB_MODULE_SYMBOL_SELF_IMPORT;
        }
        if (match->kind != imports[i].kind) {
            clear_outputs(out, import_count);
            return LAB_MODULE_SYMBOL_TYPE_MISMATCH;
        }
        out[i] = (LabModuleResolution){
            .address = match->address,
            .size = match->size,
            .module = match->module,
            .resolved = true,
        };
    }
    return LAB_MODULE_SYMBOL_OK;
}
