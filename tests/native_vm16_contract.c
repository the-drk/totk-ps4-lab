#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "native_vm16.h"
#include "native_image16.h"
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); abort(); } } while (0)
static LabNativeVm16 *watched;
static unsigned faults;
static uint32_t random_state = UINT32_C(0x4e564d31);
static unsigned next_random(void) {
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return random_state;
}
static void model_contract(void) {
    enum { COUNT = 130, STEPS = 3000 };
    int permission[COUNT];
    unsigned dirty[COUNT] = {0};
    unsigned char value[COUNT] = {0};
    watched = lab_vm16_reserve(0, COUNT * LAB_VM16_PAGE, 1);
    REQUIRE(watched);
    unsigned char *base = lab_vm16_base(watched);
    for (size_t i = 0; i < COUNT; ++i) permission[i] = LAB_VM16_RESERVED;
    for (unsigned step = 0; step < STEPS; ++step) {
        size_t first = next_random() % COUNT;
        size_t length = 1 + next_random() % (COUNT - first);
        unsigned operation = next_random() % 6;
        if (operation == 0) {
            int valid = 1;
            for (size_t i = first; i < first + length; ++i)
                if (permission[i] != LAB_VM16_RESERVED) valid = 0;
            REQUIRE(lab_vm16_commit(watched, first * LAB_VM16_PAGE, length * LAB_VM16_PAGE) == valid);
            if (valid) for (size_t i = first; i < first + length; ++i) permission[i] = LAB_VM16_RW;
        } else if (operation == 1) {
            REQUIRE(lab_vm16_decommit(watched, first * LAB_VM16_PAGE, length * LAB_VM16_PAGE));
            for (size_t i = first; i < first + length; ++i) {
                permission[i] = LAB_VM16_RESERVED; dirty[i] = 0; value[i] = 0;
            }
        } else if (operation == 2) {
            int target = (int)(next_random() % 3), valid = 1;
            for (size_t i = first; i < first + length; ++i)
                if (permission[i] == LAB_VM16_RESERVED) valid = 0;
            REQUIRE(lab_vm16_protect(watched, first * LAB_VM16_PAGE, length * LAB_VM16_PAGE, target) == valid);
            if (valid) for (size_t i = first; i < first + length; ++i) permission[i] = target;
        } else if (operation == 3) {
            for (size_t i = first; i < first + length; ++i) if (permission[i] == LAB_VM16_RW) {
                value[i] = (unsigned char)next_random();
                *(volatile unsigned char *)(base + i * LAB_VM16_PAGE) = value[i]; dirty[i] = 1;
            }
        } else if (operation == 4) {
            uintptr_t pages[COUNT];
            size_t capacity = next_random() % (COUNT + 1), expected = 0;
            int reset = next_random() & 1;
            uint64_t found = lab_vm16_written(watched, first * LAB_VM16_PAGE,
                length * LAB_VM16_PAGE, pages, capacity, reset);
            for (size_t i = first; i < first + length && expected < capacity; ++i) if (dirty[i]) {
                REQUIRE(pages[expected++] == (uintptr_t)base + i * LAB_VM16_PAGE);
                if (reset) dirty[i] = 0;
            }
            REQUIRE(found == expected);
        } else {
            size_t byte_first = first * LAB_VM16_PAGE + next_random() % LAB_VM16_PAGE;
            size_t byte_end = (first + length) * LAB_VM16_PAGE - next_random() % LAB_VM16_PAGE;
            if (byte_end <= byte_first) byte_end = byte_first + 1;
            int valid = 1, readable = 1;
            for (size_t i = byte_first / LAB_VM16_PAGE; i <= (byte_end - 1) / LAB_VM16_PAGE; ++i) {
                if (permission[i] != LAB_VM16_RW) valid = 0;
                if (permission[i] == LAB_VM16_RESERVED || permission[i] == LAB_VM16_NONE) readable = 0;
            }
            REQUIRE(lab_vm16_can_read(watched, byte_first, byte_end - byte_first) == readable);
            REQUIRE(lab_vm16_can_write(watched, byte_first, byte_end - byte_first) == valid);
            REQUIRE(lab_vm16_prepare_write(watched, byte_first, byte_end - byte_first) == valid);
            if (valid) for (size_t i = byte_first / LAB_VM16_PAGE; i <= (byte_end - 1) / LAB_VM16_PAGE; ++i)
                dirty[i] = 1;
        }
        // Independent run oracle after every operation, including rejected
        // mixed-range mutations; inspect ordinary bytes only when accessible.
        for (size_t i = 0; i < COUNT; ++i) {
            size_t expected_end = i + 1, actual_end;
            while (expected_end < COUNT && permission[expected_end] == permission[i]) ++expected_end;
            REQUIRE(lab_vm16_state(watched, i * LAB_VM16_PAGE + 7, &actual_end) == permission[i]);
            REQUIRE(actual_end == expected_end * LAB_VM16_PAGE);
            if (permission[i] == LAB_VM16_READ || permission[i] == LAB_VM16_RW)
                REQUIRE(*(volatile unsigned char *)(base + i * LAB_VM16_PAGE) == value[i]);
        }
    }
    REQUIRE(lab_vm16_free(watched)); watched = NULL;
}
static void fault(int signal, siginfo_t *info, void *raw) {
    ucontext_t *context = raw;
#if defined(__ORBIS__)
    int write = (context->uc_mcontext.mc_err & 2) != 0;
#else
    int write = (context->uc_mcontext.gregs[REG_ERR] & 2) != 0;
#endif
    if (signal == SIGSEGV && lab_vm16_write_fault(watched, (uintptr_t)info->si_addr, write)) {
        __atomic_add_fetch(&faults, 1, __ATOMIC_RELAXED);
        return;
    }
    _Exit(90);
}
static void *writer(void *raw) {
    uintptr_t index = (uintptr_t)raw;
    unsigned char *base = lab_vm16_base(watched);
    for (size_t i = 0; i < 20000; ++i)
        __atomic_add_fetch((uint64_t *)(base + index * LAB_VM16_PAGE), 1, __ATOMIC_RELAXED);
    return NULL;
}
int main(void) {
    const size_t bytes = 8 * LAB_VM16_PAGE;
    REQUIRE(!lab_vm16_reserve(0, 4096, 1));
    REQUIRE(!lab_vm16_reserve(1, bytes, 1));
    REQUIRE(!lab_vm16_reserve(0, SIZE_MAX, 0));
    watched = lab_vm16_reserve(0, bytes, 1);
    REQUIRE(watched && lab_vm16_size(watched) == bytes);
    unsigned char *base = lab_vm16_base(watched);
    REQUIRE(!((uintptr_t)base % LAB_VM16_PAGE));
    size_t end;
    REQUIRE(lab_vm16_state(watched, 0, &end) == LAB_VM16_RESERVED && end == bytes);
    REQUIRE(!lab_vm16_commit(watched, 4096, LAB_VM16_PAGE));
    REQUIRE(!lab_vm16_protect(watched, 0, LAB_VM16_PAGE, LAB_VM16_RW));
    REQUIRE(!lab_vm16_write_fault(watched, (uintptr_t)base, 1));
    REQUIRE(lab_vm16_commit(watched, 0, bytes));
    REQUIRE(!lab_vm16_commit(watched, 0, bytes));
    REQUIRE(!lab_vm16_reserve((uintptr_t)base, bytes, 0));
    REQUIRE(!lab_vm16_write_fault(watched, (uintptr_t)base, 0));
    REQUIRE(!lab_vm16_write_fault(watched, (uintptr_t)base + bytes, 1));
    struct sigaction action, old;
    memset(&action, 0, sizeof(action));
    action.sa_sigaction = fault; action.sa_flags = SA_SIGINFO;
    REQUIRE(!sigemptyset(&action.sa_mask) && !sigaction(SIGSEGV, &action, &old));
    for (size_t i = 0; i < bytes; ++i) REQUIRE(base[i] == 0);
    // Ordinary stores, same-value stores, memset and atomic RMW bypass API.
    *(volatile unsigned char *)(base + 7 * LAB_VM16_PAGE) = 0;
    memset(base + 3 * LAB_VM16_PAGE, 0x7c, LAB_VM16_PAGE);
    *(volatile uint64_t *)(base + LAB_VM16_PAGE - 8) = UINT64_C(0x1234567812345678);
    uintptr_t pages[8];
    REQUIRE(lab_vm16_written(watched, 0, bytes, NULL, 0, 1) == 0);
    REQUIRE(lab_vm16_written(watched, 0, bytes, pages, 8, 0) == 3);
    REQUIRE(pages[0] == (uintptr_t)base && pages[1] == (uintptr_t)base + 3 * LAB_VM16_PAGE
        && pages[2] == (uintptr_t)base + 7 * LAB_VM16_PAGE);
    REQUIRE(lab_vm16_written(watched, 0, bytes, pages, 1, 1) == 1);
    REQUIRE(lab_vm16_written(watched, 0, bytes, pages, 8, 1) == 2);
    REQUIRE(pages[0] == (uintptr_t)base + 3 * LAB_VM16_PAGE);
    REQUIRE(lab_vm16_written(watched, 0, bytes, pages, 8, 0) == 0);
    REQUIRE(lab_vm16_protect(watched, 7 * LAB_VM16_PAGE, LAB_VM16_PAGE, LAB_VM16_READ));
    REQUIRE(!lab_vm16_write_fault(watched, (uintptr_t)base + 7 * LAB_VM16_PAGE, 1));
    REQUIRE(lab_vm16_protect(watched, 7 * LAB_VM16_PAGE, LAB_VM16_PAGE, LAB_VM16_RW));
    pthread_t threads[8];
    for (uintptr_t i = 0; i < 8; ++i) REQUIRE(!pthread_create(&threads[i], NULL, writer, (void *)(i % 4)));
    REQUIRE(lab_vm16_written(watched, 0, bytes, pages, 8, 0) <= 4);
    for (size_t i = 0; i < 8; ++i) REQUIRE(!pthread_join(threads[i], NULL));
    for (size_t i = 0; i < 4; ++i) {
        uint64_t initial = i == 3 ? UINT64_C(0x7c7c7c7c7c7c7c7c) : 0;
        REQUIRE(*(uint64_t *)(base + i * LAB_VM16_PAGE) == initial + 40000);
    }
    REQUIRE(lab_vm16_written(watched, 0, bytes, pages, 8, 1) == 4);
    // An unaligned store spanning native units must fault/retry each unit and
    // report both. Inline assembly prevents memcpy lowering into scalar pieces.
    unsigned char vector[16];
    memset(vector, 0x5a, sizeof(vector));
    __asm__ volatile("movdqu (%0), %%xmm0\n\tmovdqu %%xmm0, (%1)"
        : : "r"(vector), "r"(base + 5 * LAB_VM16_PAGE - 8) : "xmm0", "memory");
    REQUIRE(lab_vm16_written(watched, 0, bytes, pages, 8, 1) == 2);
    REQUIRE(pages[0] == (uintptr_t)base + 4 * LAB_VM16_PAGE
        && pages[1] == (uintptr_t)base + 5 * LAB_VM16_PAGE);
    for (size_t i = 0; i < sizeof(vector); ++i) REQUIRE(base[5 * LAB_VM16_PAGE - 8 + i] == 0x5a);
    REQUIRE(lab_vm16_decommit(watched, LAB_VM16_PAGE, 2 * LAB_VM16_PAGE));
    REQUIRE(lab_vm16_state(watched, LAB_VM16_PAGE, &end) == LAB_VM16_RESERVED && end == 3 * LAB_VM16_PAGE);
    REQUIRE(!lab_vm16_protect(watched, 0, bytes, LAB_VM16_READ));
    REQUIRE(lab_vm16_state(watched, 0, &end) == LAB_VM16_RW && end == LAB_VM16_PAGE);
    REQUIRE(lab_vm16_commit(watched, LAB_VM16_PAGE, 2 * LAB_VM16_PAGE));
    for (size_t i = LAB_VM16_PAGE; i < 3 * LAB_VM16_PAGE; ++i) REQUIRE(base[i] == 0);
    REQUIRE(*(uint64_t *)base == 40000);
    REQUIRE(*(uint64_t *)(base + 3 * LAB_VM16_PAGE) == UINT64_C(0x7c7c7c7c7c7c7c7c) + 40000);
    REQUIRE(lab_vm16_written(watched, 0, bytes, pages, 8, 0) == 0);
    *(volatile unsigned char *)(base + LAB_VM16_PAGE) = 17;
    REQUIRE(lab_vm16_written(watched, 0, bytes, pages, 8, 1) == 1);
    REQUIRE(pages[0] == (uintptr_t)base + LAB_VM16_PAGE);
    REQUIRE(!sigaction(SIGSEGV, &old, NULL));
    REQUIRE(faults >= 8 && lab_vm16_free(watched));
    watched = NULL;
    LabNativeVm16 *plain = lab_vm16_reserve(0, LAB_VM16_PAGE, 0);
    REQUIRE(plain && lab_vm16_commit(plain, 0, LAB_VM16_PAGE));
    REQUIRE(lab_vm16_written(plain, 0, LAB_VM16_PAGE, pages, 8, 0) == UINT64_MAX);
    *(volatile unsigned char *)lab_vm16_base(plain) = 42;
    REQUIRE(!lab_vm16_reserve((uintptr_t)lab_vm16_base(plain), LAB_VM16_PAGE, 0));
    REQUIRE(*(volatile unsigned char *)lab_vm16_base(plain) == 42);
    REQUIRE(lab_vm16_free(plain));
    // Sparse bitmap boundaries: partial words and 63/64, 127/128 transitions.
    watched = lab_vm16_reserve(0, 130 * LAB_VM16_PAGE, 1);
    REQUIRE(watched && lab_vm16_commit(watched, 0, 130 * LAB_VM16_PAGE));
    base = lab_vm16_base(watched);
    REQUIRE(!sigaction(SIGSEGV, &action, &old));
    const size_t indices[] = {0, 63, 64, 127, 128, 129};
    for (size_t i = 0; i < 6; ++i) *(volatile unsigned char *)(base + indices[i] * LAB_VM16_PAGE) = 1;
    REQUIRE(lab_vm16_written(watched, 63 * LAB_VM16_PAGE, 66 * LAB_VM16_PAGE, pages, 8, 0) == 4);
    REQUIRE(pages[0] == (uintptr_t)base + 63 * LAB_VM16_PAGE
        && pages[3] == (uintptr_t)base + 128 * LAB_VM16_PAGE);
    REQUIRE(lab_vm16_written(watched, 0, 130 * LAB_VM16_PAGE, pages, 2, 1) == 2);
    REQUIRE(lab_vm16_written(watched, 0, 130 * LAB_VM16_PAGE, pages, 8, 1) == 4);
    REQUIRE(pages[0] == (uintptr_t)base + 64 * LAB_VM16_PAGE
        && pages[3] == (uintptr_t)base + 129 * LAB_VM16_PAGE);
    REQUIRE(lab_vm16_written(watched, 0, 130 * LAB_VM16_PAGE, pages, 8, 0) == 0);
    REQUIRE(lab_vm16_prepare_write(watched, 64 * LAB_VM16_PAGE - 1, 2));
    REQUIRE(lab_vm16_written(watched, 0, 130 * LAB_VM16_PAGE, pages, 8, 1) == 2);
    REQUIRE(pages[0] == (uintptr_t)base + 63 * LAB_VM16_PAGE
        && pages[1] == (uintptr_t)base + 64 * LAB_VM16_PAGE);
    REQUIRE(lab_vm16_prepare_write(watched, 128 * LAB_VM16_PAGE, 2 * LAB_VM16_PAGE));
    REQUIRE(lab_vm16_written(watched, 0, 130 * LAB_VM16_PAGE, pages, 8, 1) == 2);
    REQUIRE(pages[0] == (uintptr_t)base + 128 * LAB_VM16_PAGE
        && pages[1] == (uintptr_t)base + 129 * LAB_VM16_PAGE);
    REQUIRE(lab_vm16_free(watched));
    watched = NULL;
    model_contract();
    // A copied page must trap its first ordinary store, including after reset.
    // No prepare_write here: this exercises the installed CPU fault router.
    unsigned char seed = 0x5a;
    LabNativeImageSegment16 segment = {{0, LAB_VM16_PAGE, LAB_VM16_RW}, &seed, 1};
    watched = lab_native_image16_load_watched(0, LAB_VM16_PAGE, &segment, 1);
    REQUIRE(watched);
    volatile unsigned char *payload = lab_vm16_base(watched);
    REQUIRE(payload[0] == seed);
    for (unsigned round = 0; round < 2; ++round) {
        REQUIRE(!lab_vm16_written(watched, 0, LAB_VM16_PAGE, pages, 8, 0));
        unsigned before = __atomic_load_n(&faults, __ATOMIC_RELAXED);
        payload[0] = (unsigned char)round;
        payload[1] = 42;
        REQUIRE(__atomic_load_n(&faults, __ATOMIC_RELAXED) == before + 1);
        REQUIRE(payload[0] == round && payload[1] == 42);
        REQUIRE(lab_vm16_written(watched, 0, LAB_VM16_PAGE, pages, 8, 1) == 1);
        REQUIRE(pages[0] == (uintptr_t)payload);
    }
    REQUIRE(lab_vm16_free(watched));
    watched = NULL;
    REQUIRE(!sigaction(SIGSEGV, &old, NULL));
    puts("PASS explicit VM16: native pointers, commit/protect/decommit, zero recommit, reservation collision, sorted bounded reset, ordinary/atomic stores, concurrent first writers; reset requires quiescence");
    return 0;
}
