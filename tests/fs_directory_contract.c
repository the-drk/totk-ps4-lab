// Descriptor-anchored traversal under deterministic pathname replacement.
#include "platform.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum { ENTRIES = 128 };
static char parent[256], original[300], moved[300];
typedef struct { unsigned char seen[ENTRIES]; unsigned count; int bad, replaced; } Oracle;
static int fixture(const char *dir, unsigned id, int replacement) {
    char path[400];
    snprintf(path, sizeof(path), "%s/item-%03u", dir, id);
    if (replacement) {
        int fd = open(path, O_CREAT | O_EXCL | O_WRONLY, 0600);
        return fd >= 0 && !close(fd);
    }
    if (id % 3 == 0) return !mkdir(path, 0700);
    if (id % 3 == 1) return !symlink("missing-target", path);
    int fd = open(path, O_CREAT | O_EXCL | O_WRONLY, 0600);
    if (fd < 0) return 0;
    int ok = !ftruncate(fd, (off_t)(id * 31 + 7));
    return !close(fd) && ok;
}
static int visit(const char *name, int kind, uint64_t size, void *raw) {
    Oracle *o = raw;
    unsigned id = ENTRIES;
    int used = 0;
    if (sscanf(name, "item-%u%n", &id, &used) != 1 || name[used] || id >= ENTRIES || o->seen[id]) {
        o->bad = 1; return 0;
    }
    o->seen[id] = 1;
    ++o->count;
    int expected = id % 3 == 0 ? PLAT_FS_DIR : id % 3 == 1 ? PLAT_FS_LINK : PLAT_FS_FILE;
    if (kind != expected || size != (id % 3 == 2 ? id * 31u + 7u : 0)) o->bad = 1;
    if (!o->replaced) {
        o->replaced = 1;
        if (rename(original, moved) || mkdir(original, 0700)) { o->bad = 1; return 0; }
        // Every name exists in both trees. Path-based metadata would silently
        // report the replacement tree instead of failing, making this a strong
        // oracle for descriptor-relative metadata rather than just a rename test.
        for (unsigned i = 0; i < ENTRIES; ++i)
            if (!fixture(original, i, 1)) { o->bad = 1; return 0; }
    }
    errno = EACCES;
    return !o->bad;
}
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main(void) {
    char path[] = "/tmp/totk-directory-XXXXXX";
    REQUIRE(mkdtemp(path));
    snprintf(parent, sizeof(parent), "%s", path);
    snprintf(original, sizeof(original), "%s/listing", parent);
    snprintf(moved, sizeof(moved), "%s/moved", parent);
    REQUIRE(!mkdir(original, 0700));
    // Permuted creation order keeps the oracle independent of readdir ordering.
    for (unsigned i = 0; i < ENTRIES; ++i) REQUIRE(fixture(original, (i * 37) % ENTRIES, 0));
    Oracle o = {0};
    REQUIRE(plat_fs_list(original, visit, &o) == PLAT_FS_OK && !o.bad && o.replaced && o.count == ENTRIES);
    for (unsigned i = 0; i < ENTRIES; ++i) REQUIRE(o.seen[i]);
    for (unsigned i = 0; i < ENTRIES; ++i) {
        char old[400], new_path[400];
        snprintf(old, sizeof(old), "%s/item-%03u", moved, i);
        snprintf(new_path, sizeof(new_path), "%s/item-%03u", original, i);
        REQUIRE(plat_fs_kind(new_path) == PLAT_FS_FILE);
        REQUIRE(!unlink(new_path));
        if (i % 3 == 0) REQUIRE(!rmdir(old));
        else REQUIRE(!unlink(old));
    }
    REQUIRE(!rmdir(original) && !rmdir(moved) && !rmdir(parent));
    puts("PASS descriptor-anchored listing: 128 independently modeled entries survive callback pathname replacement");
    return 0;
}
