#include "native_zstd16.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <zstd.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "native_zstd16 line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

enum ReadMode { NORMAL, SHORT_READ, PREMATURE_EOF, IO_ERROR, RESIZE };
static enum ReadMode read_mode;
static unsigned read_calls;
static int fixture_fd;
static off_t fixture_end;

int64_t __real_plat_file_pread(PlatFile *file, void *buffer, uint32_t bytes, uint64_t offset);
int64_t __wrap_plat_file_pread(PlatFile *file, void *buffer, uint32_t bytes, uint64_t offset) {
    ++read_calls;
    if (read_mode == PREMATURE_EOF && read_calls == 2) return 0;
    if (read_mode == IO_ERROR && read_calls == 2) { errno = EIO; return -1; }
    if (bytes > 31 && read_mode != NORMAL) bytes = 31;
    int64_t got = __real_plat_file_pread(file, buffer, bytes, offset);
    if (read_mode == RESIZE && read_calls == 1 && ftruncate(fixture_fd, fixture_end + 1))
        abort();
    return got;
}

static int file_cases(uintptr_t address, const unsigned char *compressed, size_t bytes,
    const unsigned char *data, size_t decoded_bytes) {
    const uint64_t offset = (UINT64_C(1) << 32) + 37;
    const uint64_t second = offset + bytes + 4;
    char path[] = "/tmp/lab-zstd-resource-XXXXXX";
    fixture_fd = mkstemp(path);
    CHECK(fixture_fd >= 0);
    CHECK(pwrite(fixture_fd, compressed, bytes, (off_t)offset) == (ssize_t)bytes);
    CHECK(pwrite(fixture_fd, compressed, bytes, (off_t)second) == (ssize_t)bytes);
    fixture_end = (off_t)(second + bytes);
    PlatFile *file = plat_file_open(path);
    CHECK(file && unlink(path) == 0);

    read_calls = 0;
    CHECK(!lab_native_zstd16_load_file(address, file, UINT64_MAX, bytes, decoded_bytes));
    CHECK(!lab_native_zstd16_load_file(address, file, INT64_MAX - 1, bytes, decoded_bytes));
    CHECK(!lab_native_zstd16_load_file(address, file, second, bytes + 1, decoded_bytes));
    CHECK(!lab_native_zstd16_load_file(address, file, offset, bytes, 0));
    CHECK(!read_calls);
    // A valid frame followed by other container bytes must not decode as one slice.
    CHECK(!lab_native_zstd16_load_file(address, file, offset, bytes + 1, decoded_bytes));

    for (enum ReadMode mode = PREMATURE_EOF; mode <= RESIZE; ++mode) {
        read_mode = mode;
        read_calls = 0;
        CHECK(!lab_native_zstd16_load_file(address, file, offset, bytes, decoded_bytes));
        CHECK(read_calls >= 2);
    }
    CHECK(ftruncate(fixture_fd, fixture_end) == 0);
    read_mode = SHORT_READ;
    read_calls = 0;
    LabNativeImage16 *image = lab_native_zstd16_load_file(address, file, second, bytes, decoded_bytes);
    CHECK(image && read_calls >= 2);
    CHECK((uintptr_t)lab_native_image16_base(image) == address &&
          !memcmp(lab_native_image16_base(image), data, decoded_bytes));
    lab_native_image16_free(image);
    read_mode = NORMAL;
    plat_file_close(file);
    CHECK(close(fixture_fd) == 0);
    return 0;
}

int main(void) {
    enum { BYTES = 2 * LAB_VM16_PAGE + 13, MAPPED = 3 * LAB_VM16_PAGE };
    // Keep exact-address retries clear of host allocator and sanitizer mappings.
    const uintptr_t address = UINT64_C(0x62000000);
    unsigned char data[BYTES];
    for (size_t i = 0; i < sizeof(data); ++i)
        data[i] = (unsigned char)((i * 31) ^ (i >> 7));
    size_t capacity = ZSTD_compressBound(sizeof(data));
    unsigned char *compressed = malloc(2 * capacity);
    ZSTD_CCtx *encoder = ZSTD_createCCtx();
    CHECK(compressed && encoder);
    CHECK(!ZSTD_isError(ZSTD_CCtx_setParameter(encoder, ZSTD_c_checksumFlag, 1)));
    for (int declared = 0; declared <= 1; ++declared) {
        CHECK(!ZSTD_isError(ZSTD_CCtx_setParameter(encoder, ZSTD_c_contentSizeFlag, declared)));
        size_t bytes = ZSTD_compress2(encoder, compressed, capacity, data, sizeof(data));
        CHECK(!ZSTD_isError(bytes));
        CHECK(ZSTD_getFrameContentSize(compressed, bytes) ==
              (declared ? BYTES : ZSTD_CONTENTSIZE_UNKNOWN));
        LabNativeImage16 *image = lab_native_zstd16_load(address, compressed, bytes, BYTES);
        CHECK(image);
        const unsigned char *base = lab_native_image16_base(image);
        CHECK((uintptr_t)base == address && !memcmp(base, data, BYTES));
        for (size_t i = BYTES; i < MAPPED; ++i) CHECK(base[i] == 0);
        CHECK(!lab_native_zstd16_load(address, compressed, bytes, BYTES));
        CHECK(!memcmp(base, data, BYTES));
        lab_native_image16_free(image);
        CHECK(!lab_native_zstd16_load(address, compressed, bytes, BYTES - 1));
        CHECK(!lab_native_zstd16_load(address, compressed, bytes, BYTES + 1));
        CHECK(!lab_native_zstd16_load(address, compressed, bytes - 1, BYTES));
        compressed[bytes] = 0;
        CHECK(!lab_native_zstd16_load(address, compressed, bytes + 1, BYTES));
        memcpy(compressed + bytes, compressed, bytes);
        CHECK(!lab_native_zstd16_load(address, compressed, 2 * bytes, BYTES));
        compressed[bytes - 1] ^= 1; // checksum failure after decoding payload
        CHECK(!lab_native_zstd16_load(address, compressed, bytes, BYTES));
        compressed[bytes - 1] ^= 1;
        image = lab_native_zstd16_load(address, compressed, bytes, BYTES);
        CHECK(image && (uintptr_t)lab_native_image16_base(image) == address);
        lab_native_image16_free(image);
        CHECK(file_cases(address, compressed, bytes, data, BYTES) == 0);
    }
    const unsigned char skippable[] = {0x50, 0x2a, 0x4d, 0x18, 0, 0, 0, 0};
    CHECK(!lab_native_zstd16_load(0, skippable, sizeof(skippable), 1));
    CHECK(!lab_native_zstd16_load(0, compressed, LAB_ZSTD16_MAX_BYTES + 1u, BYTES));
    CHECK(!lab_native_zstd16_load(0, compressed, 10, LAB_ZSTD16_MAX_BYTES + 1u));
    CHECK(!lab_native_zstd16_load(0, compressed, 10, 0));
    ZSTD_freeCCtx(encoder);
    free(compressed);
    printf("PASS bounded Zstandard image loading with libzstd %s\n", ZSTD_versionString());
    return 0;
}
