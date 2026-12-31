// Hosted kernel and IPC boundary with synthetic layout and no private loader.
#define _GNU_SOURCE
#include "cfg.h"
#include "host.h"
#include "ipc.h"
#include "dispatch.h"
#include "platform.h"
#include "prof.h"
#include "native_arena16.h"
#include "native_vm16.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

unsigned rt_trace;
int lab_inherit_mode;
volatile uint32_t prof_render_tid, prof_replay_tid;
LabArena16 *kernel_arena;
LabNativeVm16 *kernel_stack;
// Fixed addresses must clear the non-PIE image plus Linux's randomized brk
// window (up to 1 GiB above it); 0x30000000 collided with the heap in CI.
static const RtGuestLayout fixture = {
    .kernel = {0x60000000, 2 << 20}, .stack = {0x61000000, 1 << 20}
};

const RtGuestLayout *mem_layout(void) { return &fixture; }
int plat_mem_commit(uint64_t addr, size_t n) {
    return addr == fixture.stack.base && n == fixture.stack.size
        && lab_vm16_commit(kernel_stack, 0, n);
}
void *mem_kernel_alloc(uint64_t size, uint64_t align) {
    void *p = lab_arena16_alloc(kernel_arena, size, align);
    if (!p) abort();
    return p;
}
void mem_kernel_free(void *ptr, uint64_t size) {
    if (!lab_arena16_release(kernel_arena, ptr, size)) abort();
}

const char *cfg_get(const char *key) {
    if (lab_inherit_mode && !strcmp(key, "TOTK_ASYNC_PREEMPT")) return "1";
    return !strcmp(key, "TOTK_KSPIN_US") || !strcmp(key, "TOTK_ASYNC_PREEMPT") ? "0" : NULL;
}
const char *cfg_value(const char *key) {
    const char *value = cfg_get(key);
    if (!value) abort();
    return value;
}
int cfg_bool(const char *key) {
    if (strcmp(key, "TOTK_FREE_CORES") && strcmp(key, "TOTK_HOST_CHECKPOINT")
        && strcmp(key, "TOTK_SPIN")) abort();
    return 0;
}
int ldr_count(void) { return 0; }
const char *ldr_describe(uint64_t addr, char *buf, int n) { return rt_guest_name(addr, buf, n); }
uint64_t ldr_symbol(const char *symbol) { (void)symbol; return 0; }
int64_t frame_step_world_us(void) { return -1; }
void perf_main_thread(void) { if (prof_main_tid) abort(); prof_main_tid = plat_thread_id(); }
volatile uint32_t prof_main_tid;
void perf_core_thread(int role) {
    if (role != PCORE_MAIN || prof_main_tid != plat_thread_id()) abort();
}
int mem_heap_lazy(void) { return 0; }
int plat_mem_readable(uint64_t address, uint64_t bytes) {
    const RtRange *range = &fixture.kernel;
    return kernel_arena && bytes && address >= range->base &&
        address - range->base < range->size && bytes <= range->size - (address - range->base);
}
int mem_guest_readable(uint64_t address, uint64_t bytes) {
    return plat_mem_readable(address, bytes);
}
void rt_logf(const char *format, ...) {
    va_list args;
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
}
void audren_manager_handler(IpcSession *s, const IpcRequest *request, IpcResponse *response) {
    (void)response;
    ipc_unimplemented(s, request);
}
void nfp_user_manager_handler(IpcSession *s, const IpcRequest *request, IpcResponse *response) {
    (void)response;
    ipc_unimplemented(s, request);
}
void rt_svc(Cpu *c, uint32_t imm, uint64_t pc) {
    (void)pc;
    kern_checkpoint();
    if (!kern_svc(c, imm) && !ipc_svc(c, imm)) abort();
}
