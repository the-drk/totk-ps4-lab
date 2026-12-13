// Isolated signal ABI probe. Never installs fault handlers or redirects RIP.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <stddef.h>
#include <stdint.h>
#include <signal.h>
#include <pthread.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <ucontext.h>

#if defined(__ORBIS__)
_Static_assert(offsetof(ucontext_t, uc_mcontext) == 0x40, "reviewed PS4 overlay context");
_Static_assert(offsetof(ucontext_t, uc_mcontext.mc_rip) == 0xe0, "reviewed PS4 RIP offset");
#endif
static volatile sig_atomic_t received, valid;
static uintptr_t alt_start, alt_end;
static uintptr_t observed_rip, observed_rsp, handler_rsp, marker_address;
static void handler(int signal, siginfo_t *info, void *raw) {
    (void)info;
    ucontext_t *context = raw;
    volatile unsigned char marker;
    uintptr_t rip, rsp;
#if defined(__ORBIS__)
    rip = context->uc_mcontext.mc_rip;
    rsp = context->uc_mcontext.mc_rsp;
#else
    rip = context->uc_mcontext.gregs[REG_RIP];
    rsp = context->uc_mcontext.gregs[REG_RSP];
#endif
    // An address-taken local may live on ASan's fake stack, not the machine
    // stack delivering the signal. Read RSP directly without disabling ASan.
    uintptr_t here;
    __asm__ volatile("movq %%rsp, %0" : "=r"(here));
    observed_rip = rip; observed_rsp = rsp; handler_rsp = here;
    marker_address = (uintptr_t)&marker;
    valid = signal == SIGUSR2 && rip && rsp && here >= alt_start && here < alt_end
        && !(rsp >= alt_start && rsp < alt_end);
    received = 1;
}
int main(void) {
    const size_t bytes = 64 * 1024;
    unsigned char *memory = malloc(bytes);
    if (!memory) return 1;
    alt_start = (uintptr_t)memory; alt_end = alt_start + bytes;
    stack_t alternate = {.ss_sp = memory, .ss_size = bytes, .ss_flags = 0}, old_stack;
    struct sigaction action, old_action;
    memset(&action, 0, sizeof(action));
    action.sa_sigaction = handler;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    if (sigemptyset(&action.sa_mask) || sigaltstack(&alternate, &old_stack)) return 2;
    if (sigaction(SIGUSR2, &action, &old_action)) return 3;
    int result = pthread_kill(pthread_self(), SIGUSR2);
    if (sigaction(SIGUSR2, &old_action, NULL) || sigaltstack(&old_stack, NULL)) abort();
    free(memory);
    if (result || !received || !valid) {
        fprintf(stderr, "signal probe failed: kill=%d received=%d valid=%d "
            "rip=%#lx interrupted_rsp=%#lx handler_rsp=%#lx marker=%#lx alt=[%#lx,%#lx)\n",
            result, (int)received, (int)valid, (unsigned long)observed_rip,
            (unsigned long)observed_rsp, (unsigned long)handler_rsp,
            (unsigned long)marker_address, (unsigned long)alt_start, (unsigned long)alt_end);
        return 4;
    }
    printf("signal stack evidence: machine RSP inside alternate stack; address-taken local %s\n",
        marker_address >= alt_start && marker_address < alt_end ? "inside" : "outside (sanitizer fake stack)");
    puts("PASS signal ABI probe: native RIP/RSP capture, alternate handler stack, action/stack restoration; no interruption/redirection implementation");
    return 0;
}
