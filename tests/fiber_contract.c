// Asset-free contract tests for the fiber adapter (docs/SCHEDULER-CONTRACT.md, section F).
// No guest code, no scheduler: only context switching, per-fiber state, migration between
// threads, accounting and deliberate misuse. Death tests fork and run first, while the
// process is still single-threaded. Host only (they are compiled out with TOTK_LAB_PS4):
// fork, signals and sigaltstack are not
// assumed on the console.
#define _GNU_SOURCE
#include "platform.h"
#include "lab_fiber.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef TOTK_LAB_PS4
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

static int failures;
#define CHECK(cond) do { if (!(cond)) { ++failures; printf("FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

static PlatFiber *base_ctx;

// ---- callee-saved registers survive switches in both directions ----------------------------
unsigned lab_test_regs_roundtrip(PlatFiber *to, uint64_t seed);
__asm__(".pushsection .text\n"
        ".p2align 4\n"
        ".globl lab_test_regs_roundtrip\n"
        ".hidden lab_test_regs_roundtrip\n"
        ".type lab_test_regs_roundtrip, @function\n"
        "lab_test_regs_roundtrip:\n"
        "    pushq %rbp\n    pushq %rbx\n    pushq %r12\n    pushq %r13\n    pushq %r14\n    pushq %r15\n"
        "    subq $8, %rsp\n"
        "    movq %rsi, (%rsp)\n"
        "    leaq 1(%rsi), %rbx\n    leaq 2(%rsi), %rbp\n    leaq 3(%rsi), %r12\n"
        "    leaq 4(%rsi), %r13\n    leaq 5(%rsi), %r14\n    leaq 6(%rsi), %r15\n"
        "    call plat_fiber_switch@PLT\n"
        "    movq (%rsp), %rdx\n"
        "    xorl %eax, %eax\n"
        "    leaq 1(%rdx), %rcx\n    cmpq %rcx, %rbx\n    je 1f\n    orl $1, %eax\n1:\n"
        "    leaq 2(%rdx), %rcx\n    cmpq %rcx, %rbp\n    je 2f\n    orl $2, %eax\n2:\n"
        "    leaq 3(%rdx), %rcx\n    cmpq %rcx, %r12\n    je 3f\n    orl $4, %eax\n3:\n"
        "    leaq 4(%rdx), %rcx\n    cmpq %rcx, %r13\n    je 4f\n    orl $8, %eax\n4:\n"
        "    leaq 5(%rdx), %rcx\n    cmpq %rcx, %r14\n    je 5f\n    orl $16, %eax\n5:\n"
        "    leaq 6(%rdx), %rcx\n    cmpq %rcx, %r15\n    je 6f\n    orl $32, %eax\n6:\n"
        "    addq $8, %rsp\n"
        "    popq %r15\n    popq %r14\n    popq %r13\n    popq %r12\n    popq %rbx\n    popq %rbp\n"
        "    ret\n"
        ".size lab_test_regs_roundtrip, .-lab_test_regs_roundtrip\n"
        ".popsection\n");

static unsigned fiber_reg_mask;
static void regs_fiber(void *arg) {
    (void)arg;
    for (uint64_t seed = 0x7000;; seed += 0x111) {
        fiber_reg_mask |= lab_test_regs_roundtrip(base_ctx, seed);   // half here, half after resume
        plat_fiber_switch(base_ctx);
    }
}

static void test_callee_saved(void) {
    PlatFiber *f = plat_fiber_new(256 * 1024, regs_fiber, NULL);
    CHECK(f);
    if (!f) return;
    unsigned main_mask = 0;
    for (uint64_t seed = 0x1000; seed < 0x1000 + 64 * 0x100; seed += 0x100) {
        main_mask |= lab_test_regs_roundtrip(f, seed);
        plat_fiber_switch(f);
    }
    CHECK(main_mask == 0);
    CHECK(fiber_reg_mask == 0);
    plat_fiber_free(f);
}

// ---- floating-point control state is per fiber; a new fiber starts from the defaults ----------
static unsigned fp_start_mxcsr, fp_resume_mxcsr;
static unsigned short fp_start_cw, fp_resume_cw;
static unsigned short get_cw(void) { unsigned short cw; __asm__ volatile("fnstcw %0" : "=m"(cw)); return cw; }
static void set_cw(unsigned short cw) { __asm__ volatile("fldcw %0" : : "m"(cw)); }
static void fp_fiber(void *arg) {
    (void)arg;
    fp_start_mxcsr = _mm_getcsr();
    fp_start_cw = get_cw();
    _mm_setcsr(0x1f80 | 0x6000);   // toward zero
    set_cw(0x0f7f);                // 64-bit precision with a different rounding field
    plat_fiber_switch(base_ctx);
    fp_resume_mxcsr = _mm_getcsr();
    fp_resume_cw = get_cw();
    for (;;) plat_fiber_switch(base_ctx);
}

static void test_fp_state(void) {
    const unsigned saved_csr = _mm_getcsr();
    const unsigned short saved_cw = get_cw();
    _mm_setcsr(0x1f80 | 0x4000);   // the creator runs with rounding up
    set_cw(0x027f);
    PlatFiber *f = plat_fiber_new(256 * 1024, fp_fiber, NULL);
    CHECK(f);
    if (f) {
        plat_fiber_switch(f);
        CHECK(fp_start_mxcsr == 0x1f80);   // defaults, not inherited
        CHECK(fp_start_cw == 0x037f);
        CHECK(_mm_getcsr() == (0x1f80u | 0x4000u));   // ours restored on return
        CHECK(get_cw() == 0x027f);
        plat_fiber_switch(f);
        CHECK(fp_resume_mxcsr == (0x1f80u | 0x6000u));   // theirs restored on resume
        CHECK(fp_resume_cw == 0x0f7f);
        CHECK(_mm_getcsr() == (0x1f80u | 0x4000u));
        plat_fiber_free(f);
    }
    _mm_setcsr(saved_csr);
    set_cw(saved_cw);
}

// ---- entry alignment: SSE aligned accesses and the frame pointer at the first call ------------
static int align_frame_ok, align_sse_ok;
static void align_fiber(void *arg) {
    (void)arg;
    align_frame_ok = ((uintptr_t)__builtin_frame_address(0) % 16) == 0;
    __attribute__((aligned(16))) float v[4] = {1, 2, 3, 4};
    __asm__ volatile("movaps %0, %%xmm0" : : "m"(v) : "xmm0");   // faults if v is misaligned
    align_sse_ok = 1;
    for (;;) plat_fiber_switch(base_ctx);
}

static void test_alignment(void) {
    PlatFiber *f = plat_fiber_new(64 * 1024, align_fiber, NULL);
    CHECK(f);
    if (!f) return;
    plat_fiber_switch(f);
    CHECK(align_frame_ok);
    CHECK(align_sse_ok);
    plat_fiber_free(f);
}

// ---- ping-pong, arguments, fiber-local state --------------------------------------------------
static int pp_counter, pp_local_mismatch;
static void pp_fiber(void *arg) {
    int local = 0;
    const int step = *(const int *)arg;
    for (;;) {
        local += step;
        pp_counter += step;
        if (local != pp_counter) ++pp_local_mismatch;
        plat_fiber_switch(base_ctx);
    }
}

static void test_ping_pong(void) {
    static const int step = 3;
    PlatFiber *f = plat_fiber_new(64 * 1024, pp_fiber, (void *)&step);
    CHECK(f);
    if (!f) return;
    for (int i = 1; i <= 5000; ++i) {
        plat_fiber_switch(f);
        CHECK(pp_counter == i * step);
    }
    CHECK(pp_local_mismatch == 0);
    plat_fiber_free(f);
}

// ---- many fibers keep private stacks -----------------------------------------------------------
enum { MANY = 128, ROUNDS = 40 };
static int many_errors;
static void many_fiber(void *arg) {
    const unsigned id = (unsigned)(uintptr_t)arg;
    volatile unsigned char buffer[4096];
    for (unsigned generation = 0;; ++generation) {
        for (unsigned j = 0; j < sizeof buffer; ++j) buffer[j] = (unsigned char)(id * 31 + j + generation);
        plat_fiber_switch(base_ctx);
        for (unsigned j = 0; j < sizeof buffer; ++j)
            if (buffer[j] != (unsigned char)(id * 31 + j + generation)) { ++many_errors; break; }
    }
}

static void test_many_fibers(void) {
    const size_t live0 = lab_fiber_live_count(), reserved0 = lab_fiber_reserved_bytes();
    PlatFiber *fibers[MANY] = {0};
    for (unsigned i = 0; i < MANY; ++i) {
        fibers[i] = plat_fiber_new(128 * 1024, many_fiber, (void *)(uintptr_t)i);
        CHECK(fibers[i]);
        if (!fibers[i]) return;
    }
    CHECK(lab_fiber_live_count() == live0 + MANY);
    for (int round = 0; round < ROUNDS; ++round)
        for (unsigned i = 0; i < MANY; ++i) plat_fiber_switch(fibers[i]);
    CHECK(many_errors == 0);
    for (unsigned i = 0; i < MANY; ++i) plat_fiber_free(fibers[i]);   // suspended mid-loop
    CHECK(lab_fiber_live_count() == live0);
    CHECK(lab_fiber_reserved_bytes() == reserved0);
}

// ---- the requested stack is really usable (all but the guard) ---------------------------------
static uintptr_t deep_start, deep_target, deep_reached;
// Depth is measured from real frame addresses: frame sizes differ between compilers and sanitizers.
static __attribute__((noinline)) size_t eat(void) {
    volatile char pad[1024];
    pad[0] = 1;
    const uintptr_t used = deep_start - (uintptr_t)__builtin_frame_address(0);
    if (used < deep_target) return eat() + (size_t)pad[0];
    deep_reached = used;
    return (size_t)pad[0];
}
static void deep_fiber(void *arg) {
    (void)arg;
    deep_start = (uintptr_t)__builtin_frame_address(0);
    eat();
    for (;;) plat_fiber_switch(base_ctx);
}

static void test_stack_capacity(void) {
    PlatFiber *f = plat_fiber_new(1 << 20, deep_fiber, NULL);
    CHECK(f);
    if (!f) return;
    void *base = NULL;
    size_t bytes = 0, guard = 0;
    CHECK(lab_fiber_stack_info(f, &base, &bytes, &guard));
    CHECK(bytes >= (1u << 20) && bytes % lab_fiber_granule() == 0);
    CHECK(guard == lab_fiber_granule());
    deep_target = bytes - guard - 48 * 1024;   // leave room for the entry frames and the sanitizers
    plat_fiber_switch(f);
    CHECK(deep_reached >= deep_target && deep_reached < bytes - guard);
    plat_fiber_free(f);
    CHECK(!lab_fiber_stack_info(base_ctx, NULL, NULL, NULL));   // a thread's own context owns no stack
}

// ---- argument validation and accounting --------------------------------------------------------
static void idle_fiber(void *arg) { (void)arg; for (;;) plat_fiber_switch(base_ctx); }

static void test_creation_rules(void) {
    const size_t granule = lab_fiber_granule();
    const size_t live0 = lab_fiber_live_count(), reserved0 = lab_fiber_reserved_bytes();
    CHECK(!plat_fiber_new(64 * 1024, NULL, NULL));
    CHECK(!plat_fiber_new(0, idle_fiber, NULL));
    CHECK(!plat_fiber_new(1, idle_fiber, NULL));
    CHECK(!plat_fiber_new(granule, idle_fiber, NULL));            // a guard and nothing to run on
    CHECK(!plat_fiber_new(SIZE_MAX, idle_fiber, NULL));
    CHECK(!plat_fiber_new(SIZE_MAX - granule / 2, idle_fiber, NULL));   // rounding must not overflow
    CHECK(lab_fiber_live_count() == live0 && lab_fiber_reserved_bytes() == reserved0);
    PlatFiber *small = plat_fiber_new(2 * granule, idle_fiber, NULL);
    PlatFiber *odd = plat_fiber_new(granule + 1, idle_fiber, NULL);   // rounds up to two granules
    PlatFiber *large = plat_fiber_new(3 * granule + 5, idle_fiber, NULL);
    CHECK(small && odd && large);
    CHECK(lab_fiber_live_count() == live0 + 3);
    CHECK(lab_fiber_reserved_bytes() == reserved0 + 2 * granule + 2 * granule + 4 * granule);
    if (small) { plat_fiber_switch(small); plat_fiber_free(small); }   // the smallest allowed stack runs
    plat_fiber_free(odd);
    plat_fiber_free(large);
    plat_fiber_free(NULL);
    CHECK(lab_fiber_live_count() == live0 && lab_fiber_reserved_bytes() == reserved0);
}

// ---- a fiber migrates between threads; its stack and locals go with it ------------------------
enum { MIGRATIONS = 20000 };
static PlatFiber *mig_fiber;
static PlatFiber *mig_base[2];
static PlatFiber *mig_resumer;
static uint32_t mig_turn;
static unsigned long mig_counter, mig_thread_changes, mig_local_errors;
static uintptr_t mig_last_thread;

// Thread identity on a fiber must come from something the compiler cannot treat as constant:
// pthread_self() is a const function, so it may be computed once and reused after a fiber has
// moved to another thread (this test first failed for exactly that reason). plat_thread_id is an
// ordinary external call, and the rule F6 in docs/SCHEDULER-CONTRACT.md applies to every caller.
static uintptr_t thread_token(void) { return (uintptr_t)plat_thread_id(); }

static void migrate_fiber(void *arg) {
    (void)arg;
    unsigned long local = 0;
    for (;;) {
        ++local;
        ++mig_counter;
        if (local != mig_counter) ++mig_local_errors;
        const uintptr_t me = thread_token();
        if (mig_last_thread && me != mig_last_thread) ++mig_thread_changes;
        mig_last_thread = me;
        plat_fiber_switch(mig_resumer);   // read after every resume: the resumer differs each time
    }
}

static void migrate_worker(void *arg) {
    const unsigned me = (unsigned)(uintptr_t)arg;
    mig_base[me] = plat_fiber_self();
    for (unsigned round = 0; round < MIGRATIONS; ++round) {
        const uint32_t want = round * 2 + me;
        while (__atomic_load_n(&mig_turn, __ATOMIC_ACQUIRE) != want) plat_yield();
        mig_resumer = mig_base[me];
        plat_fiber_switch(mig_fiber);
        __atomic_store_n(&mig_turn, want + 1, __ATOMIC_RELEASE);
    }
    plat_fiber_unself();
}

static void test_migration(void) {
    mig_fiber = plat_fiber_new(256 * 1024, migrate_fiber, NULL);
    CHECK(mig_fiber);
    if (!mig_fiber) return;
    PlatThread *a = plat_thread_new_ex(migrate_worker, (void *)(uintptr_t)0, "fiber-a", 1 << 20);
    PlatThread *b = plat_thread_new_ex(migrate_worker, (void *)(uintptr_t)1, "fiber-b", 1 << 20);
    CHECK(a && b);
    if (a) plat_thread_join(a);
    if (b) plat_thread_join(b);
    if (!a || !b) return;   // a lone worker would wait for its peer; the failure is already counted
    CHECK(mig_counter == 2ul * MIGRATIONS);
    CHECK(mig_local_errors == 0);
    CHECK(mig_thread_changes == 2ul * MIGRATIONS - 1);   // strict alternation: every resume on the other thread
    plat_fiber_free(mig_fiber);
}

// ---- own context: self is idempotent and may be redone after unself ---------------------------
static void test_self_unself(void) {
    PlatFiber *again = plat_fiber_self();
    CHECK(again == base_ctx);
    plat_fiber_unself();
    plat_fiber_unself();   // already not a fiber: no effect
    base_ctx = plat_fiber_self();
    CHECK(base_ctx);
    PlatFiber *f = plat_fiber_new(64 * 1024, pp_fiber, (void *)&(const int){1});
    CHECK(f);
    if (f) {
        const int before = pp_counter;
        plat_fiber_switch(f);
        CHECK(pp_counter == before + 1);
        plat_fiber_free(f);
    }
}

// ---- informational only: cost of one switch on this host ---------------------------------------
static void test_cost_report(void) {
    PlatFiber *f = plat_fiber_new(64 * 1024, idle_fiber, NULL);
    CHECK(f);
    if (!f) return;
    enum { PAIRS = 500000 };
    const uint64_t t0 = plat_now_ns();
    for (int i = 0; i < PAIRS; ++i) plat_fiber_switch(f);
    const uint64_t dt = plat_now_ns() - t0;
    printf("INFO host switch cost: %.1f ns per switch (not an acceptance criterion; not Jaguar)\n",
           (double)dt / (2.0 * PAIRS));
    plat_fiber_free(f);
}

#ifndef TOTK_LAB_PS4
// ---- death tests: misuse and the guard page (fork; before any thread exists) -------------------
static void quiet_child(void) {
    int null = open("/dev/null", O_WRONLY);
    if (null >= 0) dup2(null, 2);
}
typedef void (*ChildFn)(void);
static int run_child(ChildFn fn) {
    fflush(NULL);
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        quiet_child();
        fn();
        _exit(0);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) != pid) return -1;
    return status;
}
static int died_with(int status, int sig) { return WIFSIGNALED(status) && WTERMSIG(status) == sig; }

static PlatFiber *child_fiber;
static void child_no_self(void) { plat_fiber_switch(plat_fiber_new(64 * 1024, idle_fiber, NULL)); }
static void child_switch_self(void) { PlatFiber *me = plat_fiber_self(); plat_fiber_switch(me); }
static void child_free_own(void) { plat_fiber_free(plat_fiber_self()); }
static void free_running_fiber(void *arg) { (void)arg; plat_fiber_free(child_fiber); }
static void child_free_running(void) {
    base_ctx = plat_fiber_self();
    child_fiber = plat_fiber_new(64 * 1024, free_running_fiber, NULL);
    plat_fiber_switch(child_fiber);
}
static void returning_fiber(void *arg) { (void)arg; }
static void child_return(void) {
    base_ctx = plat_fiber_self();
    plat_fiber_switch(plat_fiber_new(64 * 1024, returning_fiber, NULL));
}
static void unself_on_fiber(void *arg) { (void)arg; plat_fiber_unself(); }
static void child_unself_on_fiber(void) {
    base_ctx = plat_fiber_self();
    plat_fiber_switch(plat_fiber_new(64 * 1024, unself_on_fiber, NULL));
}

static void *guard_lo;
static size_t guard_len;
static void on_fault(int sig, siginfo_t *info, void *context) {
    (void)sig, (void)context;
    const char *at = info->si_addr;
    _exit(at >= (const char *)guard_lo && at < (const char *)guard_lo + guard_len ? 42 : 43);
}
static volatile int keep_recursing = 1;   // opaque to the compiler: the recursion is deliberately unbounded
static __attribute__((noinline)) size_t overflow(size_t depth) {
    volatile char pad[2048];
    pad[0] = (char)depth;
    if (keep_recursing) return overflow(depth + 1) + (size_t)pad[0];
    return 0;
}
static void overflow_fiber(void *arg) { (void)arg; overflow(0); for (;;) plat_fiber_switch(base_ctx); }
static void child_overflow(void) {
    static char alternate[64 * 1024];
    stack_t ss = {.ss_sp = alternate, .ss_size = sizeof alternate};
    sigaltstack(&ss, NULL);
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_fault;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    base_ctx = plat_fiber_self();
    PlatFiber *f = plat_fiber_new(128 * 1024, overflow_fiber, NULL);
    void *base = NULL;
    size_t bytes = 0, guard = 0;
    if (!f || !lab_fiber_stack_info(f, &base, &bytes, &guard)) _exit(44);
    guard_lo = base;
    guard_len = guard;
    plat_fiber_switch(f);
}

static void test_death(void) {
    CHECK(died_with(run_child(child_no_self), SIGABRT));
    CHECK(died_with(run_child(child_switch_self), SIGABRT));
    CHECK(died_with(run_child(child_free_own), SIGABRT));
    CHECK(died_with(run_child(child_free_running), SIGABRT));
    CHECK(died_with(run_child(child_return), SIGABRT));
    CHECK(died_with(run_child(child_unself_on_fiber), SIGABRT));
    const int status = run_child(child_overflow);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 42);   // faulted inside the guard, nowhere else
}

#endif

int main(void) {
#ifndef TOTK_LAB_PS4
    test_death();
#endif
    base_ctx = plat_fiber_self();
    CHECK(base_ctx);
    test_callee_saved();
    test_fp_state();
    test_alignment();
    test_ping_pong();
    test_many_fibers();
    test_stack_capacity();
    test_creation_rules();
    test_self_unself();
    test_migration();
    test_cost_report();
    plat_fiber_unself();
#ifdef TOTK_LAB_PS4
#define DEATH_NOTE "no fork-based death tests on the console"
#else
#define DEATH_NOTE "guard/misuse deaths"
#endif
    printf("%s fiber contract: registers, FP state, alignment, %d-fiber isolation, %d migrations, "
           DEATH_NOTE "; failures=%d\n", failures ? "FAIL" : "PASS", MANY, 2 * MIGRATIONS, failures);
    return failures != 0;
}
