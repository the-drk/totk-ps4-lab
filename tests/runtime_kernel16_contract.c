// Synthetic guest entry points, unmodified pinned scheduler, registry and dispatch.
#include "kernel.h"
#include "runtime_kernel16_loader.h"
#include "fiber_fault.h"
#include "platform.h"
#include "prof.h"
#include "native_arena16.h"
#include "native_reroute16.h"
#include "native_commit16.h"
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "kernel16 line %d: %s\n", __LINE__, #x); abort(); } } while (0)
#define BOUND UINT64_C(5000000000)
extern LabArena16 *kernel_arena;
extern int lab_dispatch_mode, lab_inherit_mode;
void lab_kernel16_ipc(Cpu *cpu);
void lab_kernel16_storage_init(const char *base, int restore);
void lab_kernel16_storage_run(Cpu *cpu);
void lab_kernel16_storage_cleanup(void);
enum { ENTRY = 0x100000, FIBER = ENTRY + 4, STACK = 65536, WORKERS = 6 };
enum { EVENT, LOCK, EXIT_FIBER, OWNER, WAITER, MIDDLE };
typedef struct {
    uint32_t handle, core, kind, priority, tid;
    uintptr_t stack, tls, tlr;
} Worker;
typedef struct {
    Worker workers[WORKERS];
    uint32_t owner, readable, lock;
    atomic_uint entered, proceed, handoffs;
    uintptr_t fiber_stack;
    unsigned char fiber[512];
} Shared;

static Shared *shared;
static uint64_t blocking;
static uint32_t main_handle;
static atomic_uint inherit_locked, inherit_go, middle_ran, middle_seen;
static void worker_entry(Cpu *c);
static void fiber_entry(Cpu *c);
int rt_linked_modules(RtModule *out, int max) {
    static const uint64_t addresses[] = {ENTRY, FIBER};
    static const GuestFn functions[] = {worker_entry, fiber_entry};
    CHECK(max > 0);
    // The inheritance control adds a host function to the module, so the pinned
    // lifted-code range check is certain to fail. It is never dispatched.
    static const uint64_t wide_addresses[] = {ENTRY, FIBER, ENTRY + 8};
    static const GuestFn wide_functions[] = {worker_entry, fiber_entry, (GuestFn)(uintptr_t)rt_svc};
    if (lab_inherit_mode) {
        out[0] = (RtModule){"scheduler", ENTRY, 4096, wide_addresses, wide_functions, 3};
        return 1;
    }
    out[0] = (RtModule){"scheduler", ENTRY, 4096, addresses, functions, 2};
    return 1;
}

static uint64_t svc(Cpu *c, unsigned code, uint64_t a, uint64_t b, uint64_t d, uint64_t e) {
    c->x[0] = a; c->x[1] = b; c->x[2] = d; c->x[3] = e;
    rt_svc(c, code, c->pc);
    return c->x[0];
}
static uint64_t wait_one(Cpu *c, uint32_t *handle, uint64_t timeout) {
    uint64_t result = svc(c, 0x18, 0, (uintptr_t)handle, 1, timeout);
    if (!result) CHECK(c->x[1] == 0);
    return result;
}
static void until_state(Cpu *c, Worker *w, int state) {
    uint64_t start = plat_now_ns();
    while (kern_thread_state(w->handle) != state) {
        CHECK(plat_now_ns() - start < BOUND);
        svc(c, 0x0b, 1000000, 0, 0, 0);
    }
}
static void close_checked(Cpu *c, uint32_t handle) {
    CHECK(!svc(c, 0x16, handle, 0, 0, 0));
    CHECK(svc(c, 0x16, handle, 0, 0, 0) == KERN_R_BAD_HANDLE);
}
static void check_context(Cpu *c) {
    CHECK(kern_cpu() == c && !(c->sp & 15));
    CHECK(!(c->tpidrro & 511) && !(c->tpidr & 15));
    CHECK(*(uint64_t *)(c->tpidrro + 0x1f8) == c->tpidrro + 0x200);
    CHECK(*(uint64_t *)c->tpidr == 0);
    *(uint64_t *)c->tpidr = c->tpidrro;
    *(uint64_t *)(c->sp - 8) = c->tpidr;
}
static void host_wait(Cpu *c) {
    // Registry must already have released the core for the blocking prefix.
    CHECK(kern_cpu() == c && !kern_core_away());
    c->x[0] += 17;
}
static void fiber_entry(Cpu *c) {
    Worker *w = (Worker *)c->x[0];
    CHECK(kern_cpu() == c && c->sp == shared->fiber_stack + STACK);
    CHECK(c->tpidr == w->tls && c->tpidrro == w->tlr && plat_thread_id() == w->tid);
    uintptr_t low, high;
    CHECK(lab_fiber_stack_bounds(&low, &high) && high - low == (256u << 20));
    CHECK(lab_fiber_committed_bytes() == 65536);
    kern_fiber_current(c);
    CHECK(c->x[0] == (uintptr_t)shared->fiber);
    svc(c, 0x0a, 0, 0, 0, 0);
    abort();
}
static void worker_entry(Cpu *c) {
    Worker *w = (Worker *)c->x[0];
    CHECK(c->sp == w->stack + STACK);
    check_context(c);
    w->tid = plat_thread_id();
    w->tls = c->tpidr;
    w->tlr = c->tpidrro;
    CHECK(w->tid && w->tid != prof_main_tid);
    CHECK(svc(c, 0x10, 0, 0, 0, 0) == w->core);
    CHECK(rt_call(c, blocking, 1, UINT64_C(25)) == 42);
    int away = kern_core_away();
    CHECK(away);
    kern_core_back(&away);
    CHECK(!away && svc(c, 0x10, 0, 0, 0, 0) == w->core);
    if (w->kind == EVENT) {
        // All six live spans must coexist through the event wait. Allocations
        // and releases contend with the coordinator creating/retiring threads.
        size_t bytes = 1025 + (w - shared->workers);
        unsigned char *scratch = mem_kernel_alloc(bytes, 4096);
        CHECK(!((uintptr_t)scratch % 4096));
        for (size_t i = 0; i < bytes; ++i) CHECK(!scratch[i]);
        memset(scratch, w->handle & 255, bytes);
        if (w < shared->workers + 2) {
            atomic_fetch_add(&shared->entered, 1);
            uint64_t start = plat_now_ns();
            while (!atomic_load(&shared->proceed)) {
                CHECK(plat_now_ns() - start < BOUND);
                plat_yield();
            }
        }
        uint64_t expected = w == shared->workers ? KERN_R_CANCELLED : 0;
        CHECK(wait_one(c, &shared->readable, BOUND) == expected);
        for (size_t i = 0; i < bytes; ++i) CHECK(scratch[i] == (w->handle & 255));
        mem_kernel_free(scratch, bytes);
    } else if (w->kind == OWNER) {
        uintptr_t addr = (uintptr_t)&shared->lock;
        __atomic_store_n(&shared->lock, w->handle | KERN_WAITERS_BIT, __ATOMIC_RELEASE);
        atomic_store(&inherit_locked, 1);
        uint64_t start = plat_now_ns();
        while (!atomic_load(&inherit_go)) {
            CHECK(plat_now_ns() - start < BOUND);
            plat_yield();
        }
        // Each SVC is a preemption point. Without inheritance the middle
        // thread takes this core while the lock is still held.
        start = plat_now_ns();
        while (!atomic_load(&middle_ran) && plat_now_ns() - start < 500000000)
            svc(c, 0x10, 0, 0, 0, 0);
        atomic_store(&middle_seen, atomic_load(&middle_ran));
        CHECK(!svc(c, 0x1b, addr, 0, 0, 0));
    } else if (w->kind == WAITER) {
        uintptr_t addr = (uintptr_t)&shared->lock;
        uint32_t owner = shared->workers[0].handle;
        CHECK(!svc(c, 0x1a, owner, addr, w->handle, 0));
        CHECK(!svc(c, 0x1b, addr, 0, 0, 0));
    } else if (w->kind == MIDDLE) {
        atomic_store(&middle_ran, 1);
    } else if (w->kind == LOCK) {
        uintptr_t addr = (uintptr_t)&shared->lock;
        CHECK(!svc(c, 0x1a, shared->owner, addr, w->handle, 0));
        unsigned rank = atomic_fetch_add(&shared->handoffs, 1);
        CHECK(rank < 3 && w->priority == 30 + rank);
        uint32_t expected = w->handle | (rank < 2 ? KERN_WAITERS_BIT : 0);
        CHECK(__atomic_load_n(&shared->lock, __ATOMIC_ACQUIRE) == expected);
        CHECK(!svc(c, 0x1b, addr, 0, 0, 0));
    } else {
        c->x[0] = (uintptr_t)shared->fiber;
        kern_fiber_switch(c);
        abort(); // ExitThread must unwind through the native base context.
    }
    CHECK(c->tpidr == w->tls && c->tpidrro == w->tlr && plat_thread_id() == w->tid);
    CHECK(*(uint64_t *)w->tls == w->tlr && *(uint64_t *)(c->sp - 8) == w->tls);
    svc(c, 0x0a, 0, 0, 0, 0);
    abort();
}

static void start_thread(Cpu *c, unsigned index, unsigned kind, unsigned core, unsigned priority) {
    Worker *w = &shared->workers[index];
    *w = (Worker){.kind = kind, .core = core,
                  .priority = priority,
                  .stack = (uintptr_t)mem_kernel_alloc(STACK, STACK)};
    c->x[4] = 40; c->x[5] = UINT64_MAX;
    CHECK(!svc(c, 0x08, 0, ENTRY, (uintptr_t)w, w->stack + STACK));
    w->handle = c->x[1];
    CHECK(kern_thread_state(w->handle) == KERN_WAIT_NONE);
    CHECK(svc(c, 0x0d, w->handle, 60, 0, 0) == KERN_R_BAD_STATE);
    CHECK(!svc(c, 0x0d, w->handle, w->priority, 0, 0));
    CHECK(!svc(c, 0x0c, 0, w->handle, 0, 0) && c->x[1] == w->priority);
    CHECK(!svc(c, 0x0f, w->handle, w->core, 1u << w->core, 0));
    CHECK(!svc(c, 0x0e, 0, 0, w->handle, 0));
    CHECK(c->x[1] == w->core && c->x[2] == (1u << w->core));
    CHECK(!svc(c, 0x09, w->handle, 0, 0, 0));
}
static void start_worker(Cpu *c, unsigned index, unsigned kind) {
    start_thread(c, index, kind, (index + 1) % 3, kind == LOCK ? 32 - index : 40);
}
static void retire(Cpu *c, unsigned index) {
    Worker *w = &shared->workers[index];
    CHECK(!wait_one(c, &w->handle, BOUND));
    CHECK(kern_thread_state(w->handle) == KERN_THREAD_EXITED);
    close_checked(c, w->handle);
    CHECK(kern_thread_state(w->handle) == -1);
    CHECK(svc(c, 0x09, w->handle, 0, 0, 0) == KERN_R_BAD_HANDLE);
    mem_kernel_free((void *)w->stack, STACK);
}
static void event_round(Cpu *c) {
    uint32_t write = kern_event_new();
    shared->readable = kern_event_readable(write);
    CHECK(wait_one(c, &shared->readable, 1000000) == KERN_R_TIMEOUT);
    CHECK(!svc(c, 0x19, main_handle, 0, 0, 0));
    CHECK(wait_one(c, &shared->readable, 0) == KERN_R_TIMEOUT);
    CHECK(wait_one(c, &shared->readable, BOUND) == KERN_R_CANCELLED);
    atomic_store(&shared->entered, 0);
    atomic_store(&shared->proceed, 0);
    start_worker(c, 0, EVENT);
    start_worker(c, 1, EVENT);
    uint64_t start = plat_now_ns();
    while (atomic_load(&shared->entered) != 2) {
        CHECK(plat_now_ns() - start < BOUND);
        plat_yield();
    }
    int held, peak;
    kern_core_stats(&held, &peak);
    CHECK(held == 3 && peak == 3);
    atomic_store(&shared->proceed, 1);
    for (unsigned i = 2; i < WORKERS; ++i) start_worker(c, i, EVENT);
    for (unsigned i = 0; i < WORKERS; ++i) until_state(c, &shared->workers[i], KERN_WAIT_SYNC);
    CHECK(lab_arena16_stats(kernel_arena).live == 3 + 4 * WORKERS);
    CHECK(!svc(c, 0x19, shared->workers[0].handle, 0, 0, 0));
    kern_event_signal(write);
    for (unsigned i = 0; i < WORKERS; ++i) retire(c, i);
    CHECK(!wait_one(c, &shared->readable, 0));
    CHECK(!svc(c, 0x17, shared->readable, 0, 0, 0));
    CHECK(wait_one(c, &shared->readable, 0) == KERN_R_TIMEOUT);
    close_checked(c, write);
    close_checked(c, shared->readable);
}
static void guest(Cpu *c) {
    Cpu *main_cpu;
    main_handle = kern_main_thread(&main_cpu);
    CHECK(main_cpu == c && plat_thread_id() == prof_main_tid);
    uint64_t base, bytes;
    kern_main_stack(&base, &bytes);
    RtRange stack = mem_layout()->stack;
    CHECK(base == stack.base + LAB_VM16_PAGE && bytes == stack.size - LAB_VM16_PAGE);
    CHECK(c->sp == stack.base + stack.size);
    check_context(c);
    c->x[4] = 27; c->x[5] = 0;
    CHECK(svc(c, 0x08, 0, ENTRY, 0, c->sp) == KERN_R_BAD_STATE && kern_threads_created() == 1);
    CHECK(!svc(c, 0x0f, main_handle, 0, 1, 0));
    lab_kernel16_ipc(c);
    lab_kernel16_storage_run(c);
    CHECK(lab_arena16_stats(kernel_arena).live == 2);
    shared = mem_kernel_alloc(sizeof(*shared), 512);
    shared->owner = main_handle;
    for (int i = 0; i < 4; ++i) {
        event_round(c);
        CHECK(lab_arena16_stats(kernel_arena).live == 3);
        atomic_store(&shared->handoffs, 0);
        shared->lock = main_handle | KERN_WAITERS_BIT;
        for (unsigned j = 0; j < 3; ++j) {
            start_worker(c, j, LOCK);
            until_state(c, &shared->workers[j], KERN_WAIT_LOCK);
        }
        CHECK(!svc(c, 0x1b, (uintptr_t)&shared->lock, 0, 0, 0));
        for (unsigned j = 0; j < 3; ++j) retire(c, j);
        CHECK(!shared->lock && atomic_load(&shared->handoffs) == 3);
        CHECK(lab_arena16_stats(kernel_arena).live == 3);
    }
    shared->fiber_stack = (uintptr_t)mem_kernel_alloc(STACK, STACK);
    c->x[0] = (uintptr_t)shared->fiber; c->x[1] = FIBER; c->x[2] = (uintptr_t)shared->workers;
    c->x[3] = shared->fiber_stack; c->x[4] = STACK; c->x[5] = 0;
    kern_fiber_initialize(c);
    start_worker(c, 0, EXIT_FIBER);
    retire(c, 0);
    c->x[0] = (uintptr_t)shared->fiber;
    kern_fiber_finalize(c);
    mem_kernel_free((void *)shared->fiber_stack, STACK);
    mem_kernel_free(shared, sizeof(*shared));
    CHECK(kern_threads_created() == 39);
    CHECK(*(uint64_t *)c->tpidr == c->tpidrro);
}

// One low-priority lock owner and a middle thread share core 1; the high-priority
// waiter blocks on the lock from core 2.
static void inherit_guest(Cpu *c) {
    Cpu *main_cpu;
    main_handle = kern_main_thread(&main_cpu);
    CHECK(main_cpu == c);
    check_context(c);
    CHECK(!svc(c, 0x0f, main_handle, 0, 1, 0));
    shared = mem_kernel_alloc(sizeof(*shared), 512);
    start_thread(c, 0, OWNER, 1, 40);
    uint64_t start = plat_now_ns();
    while (!atomic_load(&inherit_locked)) {
        CHECK(plat_now_ns() - start < BOUND);
        svc(c, 0x0b, 1000000, 0, 0, 0);
    }
    start_thread(c, 1, WAITER, 2, 30);
    until_state(c, &shared->workers[1], KERN_WAIT_LOCK);
    start_thread(c, 2, MIDDLE, 1, 35);
    atomic_store(&inherit_go, 1);
    for (unsigned i = 0; i < 3; ++i) retire(c, i);
    CHECK(!shared->lock && atomic_load(&middle_ran));
    mem_kernel_free(shared, sizeof(*shared));
}

static void arena_controls(RtRange r) {
    CHECK(!lab_arena16_create(0, r.size));
    CHECK(!lab_arena16_create((UINT64_C(1) << 39) - LAB_VM16_PAGE, r.size));
    LabArena16 *a = lab_arena16_create(r.base + LAB_VM16_PAGE, 8 * LAB_VM16_PAGE);
    CHECK(a && !lab_arena16_alloc(a, SIZE_MAX, 16) && !lab_arena16_alloc(a, 1, 3));
    unsigned char *p = lab_arena16_alloc(a, 65535, 65536);
    CHECK(p && !((uintptr_t)p % 65536));
    memset(p, 0x61, 65535);
    CHECK(!lab_arena16_create(r.base, r.size) && p[0] == 0x61);
    CHECK(!lab_arena16_alloc(a, 65536, 16) && !lab_arena16_destroy(a));
    CHECK(!lab_arena16_release(a, p + 512, SIZE_MAX));
    CHECK(!lab_arena16_release(a, p + 512, 65535));
    CHECK(!lab_arena16_release(a, p, 65536));
    CHECK(lab_arena16_release(a, p, 65535));
    CHECK(!lab_arena16_release(a, p, 65535));
    CHECK(lab_arena16_alloc(a, 65536, 65536) == p);
    for (size_t i = 0; i < 65536; ++i) CHECK(!p[i]);
    CHECK(lab_arena16_release(a, p, 65536));
    CHECK(lab_arena16_stats(a).peak == 65536 && lab_arena16_destroy(a));
}

static void identity_controls(void) {
    uint32_t usable = plat_cpu_usable();
    CHECK(usable && usable <= plat_cpu_count());
    char path[4096], module[4096], short_buffer[2] = "!";
    CHECK(plat_exe_path(path, sizeof(path)) && path[0] == '/');
    CHECK(!plat_exe_path(short_buffer, 1) && short_buffer[0] == '!');
    uintptr_t base = 0, address = (uintptr_t)worker_entry;
    CHECK(plat_module_of(address, module, sizeof(module), &base));
    CHECK(!strchr(module, '/') && !strcmp(module, strrchr(path, '/') + 1));
    CHECK(base && base == plat_exe_base() && address >= base);
    base = 42;
    CHECK(!plat_module_of(address, short_buffer, 1, &base));
    CHECK(!plat_module_of(1, short_buffer, sizeof(short_buffer), &base));
    CHECK(base == 42 && short_buffer[0] == '!');
}

int main(int argc, char **argv) {
#ifdef LAB_SYNTHETIC_LOADER
    const char *failure = lab_kernel16_load(getenv("LAB_KERNEL_MODULE"));
    if (failure) {
        fprintf(stderr, "REJECT module %s\n", failure);
        return 64;
    }
#endif
    identity_controls();
    lab_inherit_mode = argc == 3 && !strcmp(argv[1], "inherit");
    int restore = argc == 4 && !strcmp(argv[2], "restore");
    int session = 0;
#ifdef LAB_SYNTHETIC_LOADER
    extern int lab_run_session, lab_rejected_session;
    if (argc == 4 && (!strcmp(argv[2], "session-seed") || !strcmp(argv[2], "session-resume"))) {
        lab_run_session = session = 1;
        restore = !strcmp(argv[2], "session-resume");
    }
#endif
    CHECK(session || lab_inherit_mode || argc == 2 || (argc == 4 && (!strcmp(argv[2], "seed") || !strcmp(argv[2], "restore"))));
    lab_dispatch_mode = lab_inherit_mode ? 0 : atoi(argv[1]);
    CHECK(!plat_fiber_new((256u << 20) + 1, free, NULL));
    RtRange r = mem_layout()->kernel, stack = mem_layout()->stack;
    arena_controls(r);
    kernel_arena = lab_arena16_create(r.base, r.size);
    LabNativeVm16 *kernel_stack = lab_vm16_reserve(stack.base, stack.size, 0);
    LabNativeVm16 *scratch = lab_vm16_reserve(0, 2 * LAB_VM16_PAGE, 0);
    CHECK(kernel_arena && kernel_stack && scratch);
    LabNativeVm16 *duplicates[] = {scratch, scratch};
    CHECK(!lab_commit16_bind(duplicates, 2));
    CHECK(!plat_mem_commit(stack.base, LAB_VM16_PAGE));
    LabNativeVm16 *regions[] = {scratch, kernel_stack};
    CHECK(lab_commit16_bind(regions, 2) && !lab_commit16_bind(regions, 2));
    CHECK(!plat_mem_commit(r.base, r.size));
    CHECK(!plat_mem_commit(stack.base + 4096, LAB_VM16_PAGE));
    CHECK(!plat_mem_commit(stack.base, 4096));
    CHECK(!plat_mem_commit(stack.base + stack.size - LAB_VM16_PAGE, 2 * LAB_VM16_PAGE));
    CHECK(!plat_mem_commit(UINT64_MAX - LAB_VM16_PAGE + 1, LAB_VM16_PAGE));
    uintptr_t scratch_base = (uintptr_t)lab_vm16_base(scratch);
    CHECK(plat_mem_commit(scratch_base + LAB_VM16_PAGE, LAB_VM16_PAGE));
    unsigned char *sample = lab_vm16_base(scratch);
    CHECK(!sample[LAB_VM16_PAGE]);
    sample[LAB_VM16_PAGE] = 0x5a;
    CHECK(!plat_mem_commit(scratch_base, 2 * LAB_VM16_PAGE));
    CHECK(sample[LAB_VM16_PAGE] == 0x5a);
    size_t guard_end;
    CHECK(lab_vm16_state(scratch, 0, &guard_end) == LAB_VM16_RESERVED &&
          guard_end == LAB_VM16_PAGE);
    blocking = hostfn_register("_ZN2nn2fsLabWait", host_wait);
    lab_kernel16_storage_init(argc == 4 ? argv[3] : NULL, restore);
    hostfn_seal();
    CHECK(!kern_cpu() && !kern_threads_created());
    // One outer lease covers all child calls, including nonlocal exits.
    lab_reroute16_enter();
    kern_run_on_guest_main(lab_inherit_mode ? inherit_guest : guest);
    lab_reroute16_leave();
    int held, peak;
    kern_core_stats(&held, &peak);
    CHECK(!held && (lab_inherit_mode || peak == 3) && !kern_cpu());
    CHECK(kern_thread_state(main_handle) == KERN_THREAD_EXITED);
    kern_handle_close(main_handle); // terminal teardown, no subsequent guest launch
    LabArenaStats16 stats = lab_arena16_stats(kernel_arena);
    CHECK(!stats.live && !stats.occupied && stats.peak < r.size);
    CHECK(lab_vm16_state(kernel_stack, 0, &guard_end) == LAB_VM16_RESERVED &&
          guard_end == LAB_VM16_PAGE);
    CHECK(lab_vm16_state(kernel_stack, LAB_VM16_PAGE, &guard_end) == LAB_VM16_RW &&
          guard_end == stack.size);
    lab_commit16_clear();
    CHECK(!plat_mem_commit(stack.base, LAB_VM16_PAGE));
    CHECK(lab_arena16_destroy(kernel_arena) && lab_vm16_free(kernel_stack) &&
          lab_vm16_free(scratch));
    CHECK(rt_dispatch_reroute(ENTRY, fiber_entry));
    lab_kernel16_storage_cleanup();
#ifdef LAB_SYNTHETIC_LOADER
    lab_kernel16_unload();
    if (lab_rejected_session) return 65;
#endif
    if (lab_inherit_mode) {
        // argv[2] is the expected result: 1 for the pinned baseline, 0 with the backport.
        unsigned seen = atomic_load(&middle_seen);
        CHECK(seen == (unsigned)atoi(argv[2]));
        printf("PASS kernel16 inherit middle_ran_while_locked=%u\n", seen);
        return 0;
    }
    printf("PASS kernel16 mode=%d threads=39 cores=%d peak_bytes=%zu\n", lab_dispatch_mode, peak, stats.peak);
    return 0;
}
