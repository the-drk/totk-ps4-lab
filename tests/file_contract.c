// Synthetic host fixtures only. Never reads user paths or game assets.
#include "platform.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdio.h>

enum { LENGTH = 8193, THREADS = 4 };
static unsigned char contents[LENGTH];
static PlatFile *shared;
static volatile int32_t failures;

static void reader(void *raw) {
    uintptr_t id = (uintptr_t)raw;
    unsigned char buffer[97];
    for (unsigned i = 0; i < 500; ++i) {
        size_t offset = (i * 37 + id * 211) % (LENGTH - sizeof(buffer));
        int64_t count = plat_file_pread(shared, buffer, sizeof(buffer), offset);
        if (count != (int64_t)sizeof(buffer) || memcmp(buffer, contents + offset, sizeof(buffer)))
            plat_inc32(&failures);
    }
}

int main(void) {
    char path[] = "/tmp/totk-lab-file-XXXXXX";
    int fd = mkstemp(path);
    if (fd < 0) return 1;
    for (size_t i = 0; i < LENGTH; ++i) contents[i] = (unsigned char)(i * 13 + 7);
    size_t written = 0;
    while (written < LENGTH) {
        ssize_t count = write(fd, contents + written, LENGTH - written);
        if (count <= 0) { close(fd); unlink(path); return 1; }
        written += (size_t)count;
    }
    close(fd);
    shared = plat_file_open(path);
    if (!shared) { unlink(path); return 1; }
    PlatThread *threads[THREADS] = {0};
    int created = 0;
    for (; created < THREADS; ++created) {
        threads[created] = plat_thread_new(reader, (void *)(uintptr_t)created, "file-reader");
        if (!threads[created]) { ++failures; break; }
    }
    for (int i = 0; i < created; ++i) plat_thread_join(threads[i]);
    unsigned char tail[16] = {0};
    failures += plat_file_pread(shared, tail, sizeof(tail), LENGTH - 3) != 3;
    failures += memcmp(tail, contents + LENGTH - 3, 3) != 0;
    failures += plat_file_pread(shared, tail, sizeof(tail), LENGTH) != 0;
    failures += plat_file_pread(shared, tail, 0, 0) != 0;
    failures += plat_file_pread(shared, tail, 1, UINT64_MAX) != -1;
    failures += plat_file_pread(shared, tail, 2, INT64_MAX) != -1;
    plat_file_close(shared);
    char alternate[sizeof(path)];
    for (size_t i = 0; i < sizeof(path); ++i) alternate[i] = path[i] == '/' ? '\\' : path[i];
    PlatFile *normalized = plat_file_open(alternate);
    failures += normalized == NULL;
    plat_file_close(normalized);
    failures += unlink(path) != 0;
    PlatFile *missing = plat_file_open(path);
    failures += missing != NULL;
    plat_file_close(missing);
    PlatFile *directory = plat_file_open("/tmp");
    failures += directory != NULL;
    plat_file_close(directory);
    failures += plat_file_open(NULL) != NULL;
    plat_file_close(NULL);
    printf("%s positional file I/O: 2000 concurrent reads, EOF and invalid offsets; failures=%d\n",
           failures ? "FAIL" : "PASS", (int)failures);
    return failures != 0;
}
