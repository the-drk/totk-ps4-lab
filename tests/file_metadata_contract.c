// Host-created synthetic files only; no game data or console path assumptions.
#include "platform.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main(void) {
    char dir[] = "/tmp/totk-metadata-XXXXXX";
    REQUIRE(mkdtemp(dir));
    char path[256], replacement[256], fifo[256], link[256], alternate[256];
    snprintf(path, sizeof(path), "%s/data", dir);
    snprintf(replacement, sizeof(replacement), "%s/replacement", dir);
    snprintf(fifo, sizeof(fifo), "%s/fifo", dir);
    snprintf(link, sizeof(link), "%s/link", dir);
    REQUIRE(plat_dir_exists(dir) && !plat_file_exists(dir) && plat_file_size(dir) == -1);
    REQUIRE(!plat_file_exists(path) && plat_file_size(path) == -1);
    uint64_t size = 123;
    REQUIRE(!plat_file_read(path, &size) && size == 123);
    int fd = open(path, O_CREAT | O_EXCL | O_RDWR, 0600);
    REQUIRE(fd >= 0);
    REQUIRE(plat_file_exists(path) && !plat_dir_exists(path) && plat_file_size(path) == 0);
    REQUIRE(!plat_file_read(path, &size) && size == 123);
    enum { BYTES = 2 * 1024 * 1024 + 37 };
    unsigned char *source = malloc(BYTES);
    REQUIRE(source);
    for (size_t i = 0; i < BYTES; ++i) source[i] = (unsigned char)(i * 17 + i / 4096);
    size_t done = 0;
    while (done < BYTES) {
        ssize_t count = write(fd, source + done, BYTES - done);
        REQUIRE(count > 0);
        done += (size_t)count;
    }
    REQUIRE(plat_file_size(path) == BYTES);
    for (size_t i = 0; i <= strlen(path); ++i) alternate[i] = path[i] == '/' ? '\\' : path[i];
    REQUIRE(plat_file_exists(alternate) && plat_file_size(alternate) == BYTES);
    unsigned char *data = plat_file_read(alternate, &size);
    REQUIRE(data && size == BYTES && !memcmp(data, source, BYTES) && data[BYTES] == 0);
    free(data);
    data = plat_file_read(path, NULL);
    REQUIRE(data && data[BYTES] == 0);
    free(data);
    PlatFile *old = plat_file_open(path);
    REQUIRE(old);
    PlatFileId before, after, newer;
    REQUIRE(plat_file_id(old, &before) && before.size == BYTES);
    REQUIRE(symlink(path, link) == 0 && plat_file_exists(link));
    REQUIRE(rename(path, replacement) == 0);
    int other = open(path, O_CREAT | O_EXCL | O_WRONLY, 0600);
    REQUIRE(other >= 0 && write(other, "new", 3) == 3 && close(other) == 0);
    PlatFile *fresh = plat_file_open(path);
    REQUIRE(fresh && plat_file_id(fresh, &newer) && plat_file_id(old, &after));
    REQUIRE(before.volume == after.volume && before.file_id == after.file_id && after.size == BYTES);
    REQUIRE(before.volume != newer.volume || before.file_id != newer.file_id);
    unsigned char head[32];
    REQUIRE(plat_file_pread(old, head, sizeof(head), 0) == sizeof(head) && !memcmp(head, source, sizeof(head)));
    plat_file_close(fresh);
    plat_file_close(old);
    REQUIRE(ftruncate(fd, (off_t)(UINT64_C(1) << 30) + 1) == 0);
    size = 123;
    REQUIRE(!plat_file_read(replacement, &size) && size == 123);
    REQUIRE(close(fd) == 0);
    REQUIRE(mkfifo(fifo, 0600) == 0 && !plat_file_exists(fifo) && !plat_dir_exists(fifo));
    REQUIRE(plat_file_size(fifo) == -1 && !plat_file_open(fifo) && !plat_file_read(fifo, &size));
    char long_path[PLAT_PATH_MAX + 1];
    memset(long_path, 'x', sizeof(long_path));
    long_path[PLAT_PATH_MAX] = 0;
    REQUIRE(!plat_file_open(long_path) && !plat_file_exists(long_path) && plat_file_size(long_path) == -1);
    REQUIRE(!plat_file_open("") && !plat_file_exists(NULL) && !plat_dir_exists(NULL));
    memset(&before, 0xa5, sizeof(before));
    after = before;
    REQUIRE(!plat_file_id(NULL, &before) && !memcmp(&before, &after, sizeof(before)));
    free(source);
    REQUIRE(!unlink(link) && !unlink(fifo) && !unlink(path) && !unlink(replacement) && !rmdir(dir));
    puts("PASS metadata, multi-chunk whole reads, replacement identity, sparse limit and FIFO rejection");
    return 0;
}
