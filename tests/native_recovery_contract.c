// Private scratch files only. Exercise actual atomic publication and reopen
// through the same platform adapters the native runner links.
#include "platform.h"
#include "resource_cache.h"
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "recovery line %d: %s\n", __LINE__, #x); return 1; } } while (0)

typedef struct {
    uint64_t generation;
    uint8_t payload[64];
    uint64_t checksum;
} Record;

static Record make_record(uint64_t generation) {
    Record value = {.generation = generation};
    for (unsigned i = 0; i < sizeof value.payload; ++i) value.payload[i] = (uint8_t)(generation + i);
    value.checksum = lab_resource_checksum((const uint8_t *)&value, offsetof(Record, checksum));
    return value;
}

// Return -1 for an I/O error, 0 for invalid content, 1 for a complete record.
// A read error must never trigger an overwrite.
static int load(const char *path, Record *record) {
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return -1;
    uint8_t bytes[sizeof(Record) + 1];
    size_t used = 0;
    while (used < sizeof bytes) {
        ssize_t n = read(fd, bytes + used, sizeof bytes - used);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) { close(fd); return -1; }
        if (!n) break;
        used += (size_t)n;
    }
    if (close(fd)) return -1;
    if (used != sizeof(Record)) return 0;
    memcpy(record, bytes, sizeof *record);
    return record->generation && record->checksum == lab_resource_checksum(bytes, offsetof(Record, checksum));
}

static int recover(const char *primary, const char *backup) {
    Record candidate;
    int status = load(primary, &candidate);
    if (status != 0) return status;
    if (load(backup, &candidate) != 1) return -1;
    if (!plat_file_write_atomic(primary, &candidate, sizeof candidate)) return -1;
    Record restored;
    return load(primary, &restored) == 1 && !memcmp(&restored, &candidate, sizeof restored) ? 1 : -1;
}

int main(void) {
#ifdef __ORBIS__
    const char *root = "/data/totk-ps4-lab";
#else
    const char *root = "/tmp";
#endif
    char directory[96], primary[128], backup[128], stage[128];
    int n = snprintf(directory, sizeof directory, "%s/recovery-%u", root, plat_process_id());
    CHECK(n > 0 && (size_t)n < sizeof directory && !mkdir(directory, 0700));
    snprintf(primary, sizeof primary, "%s/current", directory);
    snprintf(backup, sizeof backup, "%s/backup", directory);
    snprintf(stage, sizeof stage, "%s/stage", directory);
    Record first = make_record(1), second = make_record(2), readback;
    CHECK(plat_file_write_atomic(primary, &first, sizeof first));
    CHECK(load(primary, &readback) == 1 && !memcmp(&readback, &first, sizeof first));
    CHECK(plat_file_write_atomic(backup, &readback, sizeof readback));
    CHECK(plat_file_write_atomic(stage, &second, sizeof second));
    CHECK(recover(primary, backup) == 1 && load(primary, &readback) == 1 && readback.generation == 1);
    CHECK(plat_file_replace(stage, primary));
    CHECK(load(stage, &readback) == -1 && errno == ENOENT);
    CHECK(recover(primary, backup) == 1 && load(primary, &readback) == 1 && readback.generation == 2);
    CHECK(plat_file_write_atomic(primary, &second, sizeof second - 1));
    CHECK(load(primary, &readback) == 0 && recover(primary, backup) == 1);
    CHECK(load(primary, &readback) == 1 && !memcmp(&readback, &first, sizeof first));
    second.payload[5] ^= 1;
    CHECK(plat_file_write_atomic(primary, &second, sizeof second));
    CHECK(plat_file_write_atomic(backup, &second, sizeof second));
    CHECK(recover(primary, backup) == -1 && load(primary, &readback) == 0);
    CHECK(!memcmp(&readback, &second, sizeof second));
    CHECK(plat_file_write_atomic(backup, &first, sizeof first));
    CHECK(recover(primary, backup) == 1 && load(backup, &readback) == 1);
    CHECK(!memcmp(&readback, &first, sizeof first));
    CHECK(!unlink(primary) && !unlink(backup) && !rmdir(directory));
    puts("PASS native atomic replace, backup restore, truncation and corrupt pair refusal");
    return 0;
}
