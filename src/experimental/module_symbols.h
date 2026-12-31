#ifndef LAB_MODULE_SYMBOLS_H
#define LAB_MODULE_SYMBOLS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Hosted model for resolving synthetic module imports against exports. It is
// not an ELF symbol table parser, the private 1.4.3 module set or a loader.
enum {
    LAB_MODULE_SYMBOL_NAME_MAX = 32, // includes the terminating NUL
    LAB_MODULE_SYMBOL_MAX_EXPORTS = 64,
    LAB_MODULE_SYMBOL_MAX_IMPORTS = 64,
};

typedef enum {
    LAB_MODULE_SYMBOL_FUNCTION,
    LAB_MODULE_SYMBOL_DATA,
} LabModuleSymbolKind;

typedef struct {
    const char *name;
    uintptr_t address;
    uint64_t size;
    uint32_t module;
    LabModuleSymbolKind kind;
} LabModuleExport;

typedef struct {
    const char *name;
    uint32_t module;
    LabModuleSymbolKind kind;
    bool weak;
} LabModuleImport;

typedef struct {
    uintptr_t address;
    uint64_t size;
    uint32_t module;
    bool resolved;
} LabModuleResolution;

typedef enum {
    LAB_MODULE_SYMBOL_OK,
    LAB_MODULE_SYMBOL_INVALID,
    LAB_MODULE_SYMBOL_DUPLICATE_EXPORT,
    LAB_MODULE_SYMBOL_MISSING,
    LAB_MODULE_SYMBOL_TYPE_MISMATCH,
    LAB_MODULE_SYMBOL_SELF_IMPORT,
} LabModuleSymbolResult;

// Resolve each import to a unique export from another module with the same
// kind. Unresolved weak imports produce resolved=false. On failure all output
// entries are cleared. Output capacity must hold import_count entries.
LabModuleSymbolResult lab_module_symbols_resolve(
    const LabModuleExport *exports, size_t export_count,
    const LabModuleImport *imports, size_t import_count,
    LabModuleResolution *out, size_t out_capacity);

#endif
