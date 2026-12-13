// Synthetic cost probe, not a game/FPS benchmark or console performance claim.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "native_vm16.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <ucontext.h>
static LabNativeVm16 *vm;
static uint64_t now(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts)) abort();
    return (uint64_t)ts.tv_sec * 1000000000 + ts.tv_nsec;
}
static void fault(int signal, siginfo_t *info, void *raw) {
    ucontext_t *context = raw;
#if defined(__ORBIS__)
    int write = (context->uc_mcontext.mc_err & 2) != 0;
#else
    int write = (context->uc_mcontext.gregs[REG_ERR] & 2) != 0;
#endif
    if (signal != SIGSEGV || !lab_vm16_write_fault(vm, (uintptr_t)info->si_addr, write)) _Exit(93);
}
static void sample(size_t count, size_t stride) {
    size_t bytes = count * LAB_VM16_PAGE;
    vm = lab_vm16_reserve(0, bytes, 1);
    uintptr_t *pages = malloc(count * sizeof(*pages));
    if (!vm || !pages || !lab_vm16_commit(vm, 0, bytes)) abort();
    volatile unsigned char *base = lab_vm16_base(vm);
    // Pre-fault physical pages once so the measured write-watch epoch does not
    // include anonymous first-touch allocation cost.
    for (size_t i = 0; i < count; ++i) base[i * LAB_VM16_PAGE] = 1;
    if (lab_vm16_written(vm, 0, bytes, pages, count, 1) != count) abort();
    uint64_t begin = now();
    for (unsigned repeat = 0; repeat < 1000; ++repeat)
        if (lab_vm16_written(vm, 0, bytes, pages, count, 0)) abort();
    uint64_t clean = now() - begin;
    begin = now();
    size_t dirty = 0;
    for (size_t i = 0; i < count; i += stride) { base[i * LAB_VM16_PAGE] = 2; ++dirty; }
    uint64_t first = now() - begin;
    begin = now();
    for (unsigned repeat = 0; repeat < 1000; ++repeat)
        if (lab_vm16_written(vm, 0, bytes, pages, count, 0) != dirty) abort();
    uint64_t report = now() - begin;
    begin = now();
    for (unsigned repeat = 0; repeat < 1000; ++repeat)
        for (size_t i = 0; i < count; i += stride) base[i * LAB_VM16_PAGE] = (unsigned char)repeat;
    uint64_t hot = now() - begin;
    begin = now();
    if (lab_vm16_written(vm, 0, bytes, pages, count, 1) != dirty) abort();
    uint64_t reset = now() - begin;
    printf("{\"kind\":\"synthetic_vm16_cost\",\"pages\":%zu,\"dirty\":%zu,"
        "\"repeats\":1000,\"clean_scan_total_ns\":%llu,\"first_write_total_ns\":%llu,"
        "\"report_total_ns\":%llu,\"hot_store_total_ns\":%llu,\"reset_total_ns\":%llu}\n",
        count, dirty, (unsigned long long)clean, (unsigned long long)first,
        (unsigned long long)report, (unsigned long long)hot, (unsigned long long)reset);
    free(pages);
    if (!lab_vm16_free(vm)) abort();
    vm = NULL;
}
int main(void) {
    struct sigaction action, old;
    memset(&action, 0, sizeof(action));
    action.sa_sigaction = fault; action.sa_flags = SA_SIGINFO;
    if (sigemptyset(&action.sa_mask) || sigaction(SIGSEGV, &action, &old)) abort();
    sample(256, 64);
    sample(256, 1);
    sample(4096, 64);
    sample(4096, 1);
    if (sigaction(SIGSEGV, &old, NULL)) abort();
    return 0;
}
