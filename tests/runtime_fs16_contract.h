#ifndef LAB_RUNTIME_FS16_CONTRACT_H
#define LAB_RUNTIME_FS16_CONTRACT_H
#include "host.h"

void test_fs16_register(void);
void test_fs16_thaw(uint64_t address, uint64_t bytes);
void test_fs16_io(Cpu *cpu, uint64_t file, uint64_t rom, const uint8_t *data, size_t size);
int test_fs_cleanup_dir(const char *path);
#endif
