// Hosted guest-pointer readability for pinned runtime experiments (ipc.c and
// fs_host.c import plat_mem_readable). Linux only; no Orbis equivalent implied.
#define _GNU_SOURCE
#include "readable_linux.h"
#include <limits.h>
#include <sys/uio.h>
#include <unistd.h>

int plat_mem_read(uint64_t address, void *out, size_t bytes) {
    if (bytes > SSIZE_MAX || (bytes && bytes - 1 > UINT64_MAX - address)) return 0;
    struct iovec local = {out, bytes};
    struct iovec remote = {(void *)(uintptr_t)address, bytes};
    // Fails closed, also where the kernel or a sandbox refuses the call.
    return process_vm_readv(getpid(), &local, 1, &remote, 1, 0) == (ssize_t)bytes;
}

// As upstream, zero bytes asks about the byte at address. A range that runs
// past the top of the address space is not readable; the pinned Linux code
// computes address + bytes without that check and answers yes.
int plat_mem_readable(uint64_t address, uint64_t bytes) {
    uint64_t span = bytes ? bytes : 1;
    if (span - 1 > UINT64_MAX - address) return 0;
    uint64_t last = address + (span - 1);
    for (uint64_t at = address;; at = (at | 4095) + 1) {
        uint8_t byte;
        if (!plat_mem_read(at, &byte, 1)) return 0;
        if ((at | 4095) >= last) return 1;
    }
}
