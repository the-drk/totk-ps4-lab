// Original portable process services. No child launching or loader guesses.
#include "platform.h"
#include <errno.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#if defined(__ORBIS__) || defined(LAB_KIT_ENTROPY_TEST)
// ps4-kit e06a015 links runtime/ps4_random.c directly into each application.
extern int lab_kit_entropy(void *, size_t) __asm__("getentropy");
#elif defined(__linux__)
#include <sys/random.h>
#endif

static _Atomic uint64_t g_process_start_ns;

static uint64_t monotonic_ns(void) {
    struct timespec value;
    if (clock_gettime(CLOCK_MONOTONIC, &value) || value.tv_sec < 0
        || value.tv_nsec < 0 || value.tv_nsec >= 1000000000L) return 0;
    uint64_t seconds = (uint64_t)value.tv_sec, fraction = (uint64_t)value.tv_nsec;
    if (seconds > (UINT64_MAX - fraction) / UINT64_C(1000000000)) return 0;
    return seconds * UINT64_C(1000000000) + fraction;
}

__attribute__((constructor))
static void process_start_init(void) {
    uint64_t expected = 0;
    uint64_t now = monotonic_ns();
    if (now) atomic_compare_exchange_strong(&g_process_start_ns, &expected, now);
}

_Noreturn void plat_exit(int code) { _Exit(code); }
size_t plat_getenv(const char *name, char *out, size_t cap) {
    if (!name || !*name || !out || !cap) return 0;
    const char *value = getenv(name);
    if (!value || !*value) return 0;
    size_t length = strlen(value);
    if (length >= cap) return 0;
    memcpy(out, value, length + 1);
    return length;
}
int plat_setenv(const char *name, const char *value) {
    if (!name || !*name) return 0;
    // Environment mutation must occur before concurrent readers/worker startup.
    return (value ? setenv(name, value, 1) : unsetenv(name)) == 0;
}
uint32_t plat_process_id(void) {
    pid_t pid = getpid();
    if (pid <= 0 || (uintmax_t)pid > UINT32_MAX) abort();
    return (uint32_t)pid;
}
uint64_t plat_process_cpu_ns(void) {
    struct timespec value;
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &value) || value.tv_sec < 0
        || value.tv_nsec < 0 || value.tv_nsec >= 1000000000L) return 0;
    uint64_t seconds = (uint64_t)value.tv_sec, fraction = (uint64_t)value.tv_nsec;
    if (seconds > (UINT64_MAX - fraction) / UINT64_C(1000000000)) return 0;
    return seconds * UINT64_C(1000000000) + fraction;
}
uint64_t plat_process_uptime_ns(void) {
    uint64_t now = monotonic_ns();
    if (!now) return 0;
    uint64_t start = atomic_load(&g_process_start_ns);
    if (!start) {
        uint64_t expected = 0;
        if (!atomic_compare_exchange_strong(&g_process_start_ns, &expected, now))
            start = expected;
        else
            start = now;
    }
    return now >= start ? now - start : 0;
}
int plat_random(void *out, size_t n) {
    if (!n) return 1;
    if (!out) return 0;
#if defined(__ORBIS__) || defined(LAB_KIT_ENTROPY_TEST)
    uint8_t *dst = out;
    while (n) {
        size_t chunk = n > 256 ? 256 : n;
        if (lab_kit_entropy(dst, chunk)) return 0;
        dst += chunk;
        n -= chunk;
    }
    return 1;
#elif defined(__linux__)
    uint8_t *dst = (uint8_t *)out;
    size_t done = 0;
    while (done < n) {
        size_t chunk = n - done;
        if (chunk > 256) chunk = 256;
        ssize_t got = getrandom(dst + done, chunk, 0);
        if (got < 0) {
            if (errno == EINTR) continue;
            return 0;
        }
        if (got == 0) return 0;
        done += (size_t)got;
    }
    return 1;
#else
    // Fail explicitly until a platform CSPRNG is verified.
    (void)out;
    (void)n;
    return 0;
#endif
}

#ifdef __linux__
static void resolve_locale_tag(const char *const *names, int count, char *out, size_t cap) {
    if (!out || !cap) return;
    const char *value = NULL;
    for (int i = 0; i < count; ++i) {
        const char *cand = getenv(names[i]);
        if (cand && *cand) {
            value = cand;
            break;
        }
    }
    size_t k = 0;
    if (value && strcmp(value, "C") && strncmp(value, "C.", 2) && strcmp(value, "POSIX")) {
        for (; value[k] && value[k] != '.' && value[k] != '@' && k + 1 < cap; ++k)
            out[k] = value[k] == '_' ? '-' : value[k];
    }
    out[k] = '\0';
}
#endif

const char *plat_ui_language(void) {
    static _Atomic int state;
    static char tag[32];
    if (atomic_load_explicit(&state, memory_order_acquire) != 2) {
        int expected = 0;
        if (atomic_compare_exchange_strong_explicit(&state, &expected, 1,
                memory_order_acq_rel, memory_order_acquire)) {
#ifdef __linux__
            static const char *const names[] = {"LC_ALL", "LC_MESSAGES", "LANG"};
            resolve_locale_tag(names, 3, tag, sizeof(tag));
#else
            tag[0] = '\0';
#endif
            atomic_store_explicit(&state, 2, memory_order_release);
        } else {
            while (atomic_load_explicit(&state, memory_order_acquire) != 2) {}
        }
    }
    return tag;
}

const char *plat_user_locale(void) {
    static _Atomic int state;
    static char tag[32];
    if (atomic_load_explicit(&state, memory_order_acquire) != 2) {
        int expected = 0;
        if (atomic_compare_exchange_strong_explicit(&state, &expected, 1,
                memory_order_acq_rel, memory_order_acquire)) {
#ifdef __linux__
            static const char *const names[] = {"LC_ALL", "LC_TIME", "LANG"};
            resolve_locale_tag(names, 3, tag, sizeof(tag));
#else
            tag[0] = '\0';
#endif
            atomic_store_explicit(&state, 2, memory_order_release);
        } else {
            while (atomic_load_explicit(&state, memory_order_acquire) != 2) {}
        }
    }
    return tag;
}

int plat_stderr_path(char *out, size_t cap) {
    if (!out || cap < 2) return 0;
#ifdef __linux__
    struct stat st;
    if (fstat(STDERR_FILENO, &st) != 0 || !S_ISREG(st.st_mode)) return 0;
    ssize_t n = readlink("/proc/self/fd/2", out, cap - 1);
    if (n <= 0 || (size_t)n >= cap - 1) return 0;
    out[n] = '\0';
    return 1;
#else
    (void)out;
    (void)cap;
    return 0;
#endif
}
