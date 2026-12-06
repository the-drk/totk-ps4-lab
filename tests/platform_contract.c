// Original synthetic checks against the upstream public header, not game code.
#include "platform.h"
#include <stdio.h>

static int check(int condition, const char *name) {
    printf("%s %s\n", condition ? "PASS" : "FAIL", name);
    return !condition;
}

int main(void) {
    int failed = 0;
    volatile int32_t word = 7;
    failed += check(plat_cas32(&word, 9, 7) == 7 && word == 9, "CAS returns previous value");
    failed += check(plat_cas32(&word, 11, 7) == 9 && word == 9, "failed CAS preserves value");
    failed += check(plat_xadd32(&word, 3) == 9 && word == 12, "xadd previous value");
    failed += check(plat_inc32(&word) == 13, "increment new value");
    for (uint64_t t = 0; t < 10000; ++t) {
        uint64_t actual = plat_scaled(plat_scale(19200000, 1000000000), t);
        uint64_t exact = (uint64_t)(((__uint128_t)t * 19200000) / 1000000000);
        if (actual > exact || exact - actual > 1) {
            failed += check(0, "counter scaling bound");
            break;
        }
    }
    uint32_t saved = plat_fp_get();
    plat_fp_set((saved & ~PLAT_FP_RC_MASK) | 0x6000u);
    failed += check((plat_fp_get() & PLAT_FP_RC_MASK) == 0x6000u, "MXCSR rounding roundtrip");
    plat_fp_set(saved);
    uint64_t start = plat_now_ns();
    plat_sleep_ns(2000000);
    failed += check(plat_now_ns() - start >= 2000000, "sleep not earlier than deadline");
    failed += check(plat_counter_hz() == 1000000000, "counter frequency contract");
    printf("%s: subset only; no VM, scheduler, graphics or game runtime\n", failed ? "FAIL" : "PASS");
    return failed != 0;
}
