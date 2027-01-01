#pragma once
#include <stddef.h>
#include <stdint.h>
int plat_mem_read(uint64_t address, void *out, size_t bytes);
int plat_mem_readable(uint64_t address, uint64_t bytes);
