// TEST ONLY fixtures for linking unmodified pinned fs_host.c + hostfn.c +
// dispatch.c against real src/platform/ adapters. Never enters production archives.
#define _POSIX_C_SOURCE 200809L
#include "fs.h"
#include "host.h"
#include "runtime_fs16_contract.h"
#include "platform.h"
#include "romfs_path.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char lab_fs_profile[PLAT_PATH_MAX];
char lab_fs_temp[PLAT_PATH_MAX];
uint64_t lab_mem_thaw_calls;
uint64_t lab_mem_commit_calls;

static RtConfig test_config = {
    .exefs = "",
    .romfs = "",
    .profile = lab_fs_profile,
    .boot = 0,
    .seconds = 0.0,
    .shot = NULL,
    .gpu = NULL,
    .plugin_init = NULL,
};

#ifndef LAB_PINNED_KERNEL
void rt_logf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    (void)vfprintf(stderr, fmt, ap);
    va_end(ap);
}
#endif

const RtConfig *rt_config(void) { return &test_config; }

void account_uid(uint64_t out[2]) {
    out[0] = UINT64_C(0x1122334455667788);
    out[1] = UINT64_C(0x99aabbccddeeff01);
}

const char *ldr_label(uint64_t address, int *plugin) {
    (void)address;
    if (plugin) *plugin = 0;
    return "synthetic-fs-host";
}

int ldr_plugin_count(void) { return 0; }
uint64_t plugins_import_caller(void) { return 0; }

#ifndef LAB_PINNED_KERNEL
void *mem_kernel_alloc(uint64_t size, uint64_t align) {
    size_t a = align < sizeof(void *) ? sizeof(void *) : (size_t)align;
    void *p = NULL;
    if (!size || posix_memalign(&p, a, (size_t)size)) return NULL;
    memset(p, 0, (size_t)size);
    return p;
}

void mem_kernel_free(void *p, uint64_t size) {
    (void)size;
    free(p);
}
#endif

void mem_thaw(uint64_t address, uint64_t bytes) {
#ifdef LAB_PINNED_KERNEL
    // The combined fixture supplies precommitted, unprotected guest storage.
    if (bytes && !plat_mem_readable(address, bytes)) abort();
#else
    test_fs16_thaw(address, bytes);
#endif
    __atomic_add_fetch(&lab_mem_thaw_calls, 1, __ATOMIC_RELAXED);
}

void mem_heap_commit(uint64_t address, uint64_t bytes) {
#ifdef LAB_PINNED_KERNEL
    if (bytes && !plat_mem_readable(address, bytes)) abort();
#else
    (void)address;
    (void)bytes;
#endif
    __atomic_add_fetch(&lab_mem_commit_calls, 1, __ATOMIC_RELAXED);
}

#ifndef LAB_PINNED_KERNEL
int plat_mem_readable(uint64_t address, uint64_t bytes) {
    (void)address;
    (void)bytes;
    return 0;
}
#endif

int plat_temp_dir(char *out, size_t cap) {
    if (!out || !cap || !lab_fs_temp[0]) return 0;
    return snprintf(out, cap, "%s", lab_fs_temp) < (int)cap;
}

// Minimal synthetic read-only RomFS fixture (only for fs_host delegation checks).
static const char synth_rom_mount[] = "rom";
static int synth_rom_mounted;
static const uint8_t synth_hello[] = "hello-romfs-fixture";
static const uint8_t synth_nested[] = "nested-romfs-bytes";
static uint64_t synth_open_handles[4];

int romfs_owns(const char *path) {
    if (!synth_rom_mounted || !path) return 0;
    size_t n = strlen(synth_rom_mount);
    return !strncmp(path, synth_rom_mount, n) && path[n] == ':';
}

int romfs_handle(uint64_t h) {
    return h >= ROMFS_HANDLE_BASE && h < ROMFS_HANDLE_BASE + 4;
}

uint32_t romfs_mount(const char *name) {
    if (!name || strcmp(name, synth_rom_mount)) return FS_R_INVALID;
    synth_rom_mounted = 1;
    return 0;
}

int romfs_unmount(const char *name) {
    if (!name || strcmp(name, synth_rom_mount) || !synth_rom_mounted) return 0;
    synth_rom_mounted = 0;
    return 1;
}

uint32_t romfs_open(uint64_t *out, const char *path, int mode) {
    if (mode != FS_OPEN_READ) return FS_R_UNSUPPORTED_OPEN;
    const char *rel = romfs_path_relative(synth_rom_mount, path);
    if (!rel) return FS_R_PATH_NOT_FOUND;
    uint64_t slot = 0;
    if (!strcmp(rel, "hello.txt")) slot = 1;
    else if (!strcmp(rel, "sub/nested.bin")) slot = 2;
    else return FS_R_PATH_NOT_FOUND;
    synth_open_handles[slot] = slot;
    *out = ROMFS_HANDLE_BASE + slot;
    return 0;
}

uint32_t romfs_read(uint64_t *out, uint64_t h, int64_t offset, void *buffer, uint64_t size) {
    if (!romfs_handle(h) || offset < 0) return FS_R_INVALID;
    uint64_t slot = h - ROMFS_HANDLE_BASE;
    if (slot == 0 || slot > 2 || !synth_open_handles[slot]) return FS_R_INVALID;
    const uint8_t *src = slot == 1 ? synth_hello : synth_nested;
    uint64_t len = slot == 1 ? sizeof(synth_hello) - 1u : sizeof(synth_nested) - 1u;
    if ((uint64_t)offset > len) return FS_R_OUT_OF_RANGE;
    uint64_t avail = len - (uint64_t)offset;
    uint64_t n = size < avail ? size : avail;
    if (n && !buffer) return FS_R_INVALID;
    if (n) memcpy(buffer, src + offset, (size_t)n);
    if (out) *out = n;
    return 0;
}

uint32_t romfs_size(int64_t *out, uint64_t h) {
    if (!out || !romfs_handle(h)) return FS_R_INVALID;
    uint64_t slot = h - ROMFS_HANDLE_BASE;
    if (slot == 1 && synth_open_handles[1]) { *out = (int64_t)(sizeof(synth_hello) - 1u); return 0; }
    if (slot == 2 && synth_open_handles[2]) { *out = (int64_t)(sizeof(synth_nested) - 1u); return 0; }
    return FS_R_INVALID;
}

void romfs_close(uint64_t h) {
    if (!romfs_handle(h)) return;
    uint64_t slot = h - ROMFS_HANDLE_BASE;
    if (slot < 4) synth_open_handles[slot] = 0;
}

uint32_t romfs_entry_type(int *out, const char *path) {
    if (!out) return FS_R_INVALID;
    const char *rel = romfs_path_relative(synth_rom_mount, path);
    if (!rel) return FS_R_PATH_NOT_FOUND;
    if (!strcmp(rel, "hello.txt") || !strcmp(rel, "sub/nested.bin")) { *out = FS_ENTRY_FILE; return 0; }
    if (!strcmp(rel, "sub")) { *out = FS_ENTRY_DIRECTORY; return 0; }
    return FS_R_PATH_NOT_FOUND;
}

uint32_t romfs_list(const char *path, int (*cb)(const char *name, int kind, uint64_t size, void *ctx), void *ctx) {
    if (!synth_rom_mounted || !path || !cb) return FS_R_PATH_NOT_FOUND;
    if (!strcmp(path, "rom:/")) {
        if (cb("sub", PLAT_FS_DIR, 0, ctx))
            (void)cb("hello.txt", PLAT_FS_FILE, sizeof(synth_hello) - 1u, ctx);
        return 0;
    }
    const char *rel = romfs_path_relative(synth_rom_mount, path);
    if (rel && !strcmp(rel, "sub")) {
        (void)cb("nested.bin", PLAT_FS_FILE, sizeof(synth_nested) - 1u, ctx);
        return 0;
    }
    return FS_R_PATH_NOT_FOUND;
}

uint64_t romfs_file_count(void) { return 2; }
const char *romfs_entry(uint64_t i, uint64_t *offset, uint64_t *size) {
    if (i == 0) { if (offset) *offset = 0; if (size) *size = sizeof(synth_hello) - 1u; return "hello.txt"; }
    if (i == 1) { if (offset) *offset = 64; if (size) *size = sizeof(synth_nested) - 1u; return "sub/nested.bin"; }
    return NULL;
}
const char *romfs_image_path(void) { return ""; }
size_t romfs_overlay_count(void) { return 0; }
const char *romfs_overlay(size_t k, const char **file, uint64_t *size, int *is_added) {
    (void)k; (void)file; (void)size; (void)is_added;
    return NULL;
}
void fs_trace(const char *what, const char *path) { (void)what; (void)path; }
const char *romfs_handle_name(uint64_t h) {
    if (!romfs_handle(h)) return NULL;
    uint64_t slot = h - ROMFS_HANDLE_BASE;
    return slot == 1 ? "hello.txt" : slot == 2 ? "sub/nested.bin" : NULL;
}
void romfs_crash_report(void) {}
void fs_init(void) {}

typedef struct { char **items; size_t n, cap; } CleanupList;

static int cleanup_cb(const char *name, int entry_kind, uint64_t size, void *ctx) {
    (void)entry_kind; (void)size;
    CleanupList *l = ctx;
    if (l->n == l->cap) {
        l->cap = l->cap ? l->cap * 2 : 16;
        l->items = realloc(l->items, l->cap * sizeof(*l->items));
        if (!l->items) abort();
    }
    l->items[l->n] = strdup(name);
    if (!l->items[l->n]) abort();
    ++l->n;
    return 1;
}

int test_fs_cleanup_dir(const char *path) {
    int kind = plat_fs_kind(path);
    if (kind == PLAT_FS_MISSING) return 1;
    if (kind == PLAT_FS_FILE || kind == PLAT_FS_LINK) return plat_fs_unlink(path) == PLAT_FS_OK;
    if (kind != PLAT_FS_DIR) return 0;
    CleanupList list = {0};
    if (plat_fs_list(path, cleanup_cb, &list) != PLAT_FS_OK) return 0;
    int ok = 1;
    for (size_t i = 0; i < list.n; ++i) {
        char child[PLAT_PATH_MAX * 2];
        if (snprintf(child, sizeof(child), "%s/%s", path, list.items[i]) >= (int)sizeof(child)) abort();
        ok &= test_fs_cleanup_dir(child);
        free(list.items[i]);
    }
    free(list.items);
    return ok && plat_fs_rmdir(path) == PLAT_FS_OK;
}
