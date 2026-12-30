// Hosted kernel boundary. No generated layout, general SVC service, IPC or loader.
#define _GNU_SOURCE
#include "cfg.h"
#include "host.h"
#include "dispatch.h"
#include "platform.h"
#include "prof.h"
#include "native_arena16.h"
#include "native_vm16.h"
#include <stdlib.h>
#include <string.h>
#include <sched.h>

unsigned rt_trace;
volatile uint32_t prof_render_tid, prof_replay_tid;
LabArena16 *kernel_arena;
LabNativeVm16 *kernel_stack;
static const RtGuestLayout fixture = {
    .kernel = {0x30000000, 2 << 20}, .stack = {0x31000000, 1 << 20}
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
uint32_t plat_cpu_usable(void) {
    cpu_set_t allowed;
    if (sched_getaffinity(0, sizeof(allowed), &allowed)) abort();
    return CPU_COUNT(&allowed);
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
uintptr_t plat_exe_base(void) { abort(); }
int plat_module_of(uintptr_t addr, char *name, size_t cap, uintptr_t *base) {
    (void)addr; (void)name; (void)cap; (void)base; abort();
}
void ipc_handle_closed(int kind, void *obj) { (void)kind; (void)obj; abort(); }
void rt_svc(Cpu *c, uint32_t imm, uint64_t pc) {
    (void)pc;
    kern_checkpoint();
    if (!kern_svc(c, imm)) abort();
}
