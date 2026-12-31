#include "experimental/boot_checkpoint.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "boot checkpoint line %d: %s\n", __LINE__, #expr); \
        exit(1); \
    } \
} while (0)

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    bool interrupt = !strcmp(argv[2], "interrupt");
    bool fail = !strcmp(argv[2], "fail");
    if (!interrupt && !fail && strcmp(argv[2], "complete")) return 2;
    LabBootCheckpoint boot = LAB_BOOT_CHECKPOINT_INIT;
    CHECK(lab_boot_open_rehearsal(&boot, argv[1]));
    LabBootCheckpoint second = LAB_BOOT_CHECKPOINT_INIT;
    CHECK(!lab_boot_open_rehearsal(&second, argv[1]));
    CHECK(!lab_boot_enter(&boot, 1, 0, 0));
    CHECK(!lab_boot_finish(&boot, 0, 0, 0, 0));
    for (unsigned step = 0; step < LAB_BOOT_CHECKPOINTS; ++step) {
        uint64_t ns = (step + 1u) * 17u;
        uint64_t bytes = (step + 1u) * 4096u;
        CHECK(lab_boot_enter(&boot, step, ns, bytes));
        if (interrupt && step == 8) _exit(23);
        CHECK(!lab_boot_enter(&boot, step, ns, bytes));
        CHECK(!lab_boot_finish(&boot, step, ns - 1, bytes, 0));
        int result = fail && step == 5 ? 9 : 0;
        CHECK(lab_boot_finish(&boot, step, ns + 1, bytes, result));
        if (result) {
            CHECK(!lab_boot_enter(&boot, step + 1, ns + 2, bytes));
            CHECK(!lab_boot_enter(&boot, step, ns + 2, bytes));
            break;
        }
    }
    CHECK(!lab_boot_enter(&boot, LAB_BOOT_CHECKPOINTS, 1000, 4096));
    CHECK(lab_journal_close(&boot.journal));
}
