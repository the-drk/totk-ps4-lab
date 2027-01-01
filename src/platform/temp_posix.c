// Temporary directory service, separate so a test may supply its own.
#include "platform.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

int plat_temp_dir(char *out, size_t cap) {
    if (!out || !cap) return 0;
#if defined(__ORBIS__) || defined(LAB_TEMP_ROOT)
#ifndef LAB_TEMP_ROOT
    // The console probes create files and directories under this root.
#define LAB_TEMP_ROOT "/data/totk-ps4-lab"
#endif
    const char *path = LAB_TEMP_ROOT "/tmp";
    if (mkdir(LAB_TEMP_ROOT, 0755) && errno != EEXIST) return 0;
    struct stat info;
    if (lstat(LAB_TEMP_ROOT, &info) || !S_ISDIR(info.st_mode)) return 0;
    if (mkdir(path, 0755) && errno != EEXIST) return 0;
    if (lstat(path, &info) || !S_ISDIR(info.st_mode)) return 0;
    size_t length = strlen(path);
#else
    const char *path = getenv("TMPDIR");
    if (!path || !*path) path = "/tmp";
    size_t length = strlen(path);
    while (length > 1 && path[length - 1] == '/') --length;
#endif
    if (length >= cap) return 0;
    memcpy(out, path, length);
    out[length] = '\0';
    return 1;
}
