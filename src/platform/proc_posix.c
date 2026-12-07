// Original process and loader queries: plat_exe_path, plat_exe_base, plat_module_of, plat_run_self and
// plat_commit_info from the pinned runtime's platform.h. Contract: tests/proc_contract.c.
//
// Host build (Linux): /proc, dladdr and posix_spawn. Kit build (TOTK_LAB_PS4): the console has no
// /proc, no dynamic loader the runtime can query and no child processes, so every function reports
// "unknown" (0, -1) instead of guessing. The runtime treats 0 from plat_exe_base as "offsets are absolute".
#define _GNU_SOURCE
#include "platform.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#if !defined(__linux__) || defined(TOTK_LAB_PS4)

int plat_exe_path(char *out, size_t cap) { if (out && cap) out[0] = 0; return 0; }
uintptr_t plat_exe_base(void) { return 0; }
int plat_module_of(uintptr_t addr, char *name, size_t cap, uintptr_t *base) { (void)addr, (void)name, (void)cap, (void)base; return 0; }
int plat_run_self(const char *env_name, const char *env_value, char *out, size_t cap, uint32_t timeout_ms) {
    (void)env_name, (void)env_value, (void)timeout_ms;
    if (out && cap) out[0] = 0;
    return -1;
}
void plat_commit_info(double *proc_mb, double *used_mb, double *limit_mb) {
    if (proc_mb) *proc_mb = -1;
    if (used_mb) *used_mb = -1;
    if (limit_mb) *limit_mb = -1;
}

#else

#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <sys/wait.h>

extern char **environ;

int plat_exe_path(char *out, size_t cap) {
    if (!out || cap < 2) return 0;
    const ssize_t n = readlink("/proc/self/exe", out, cap - 1);
    if (n <= 0 || (size_t)n >= cap - 1) { out[0] = 0; return 0; }
    out[n] = 0;
    return 1;
}

static void anchor(void) {}

uintptr_t plat_exe_base(void) {
    Dl_info info;
    return dladdr((void *)anchor, &info) ? (uintptr_t)info.dli_fbase : 0;   // this file is part of the executable
}

int plat_module_of(uintptr_t addr, char *name, size_t cap, uintptr_t *base) {
    Dl_info info;
    if (!name || !cap || !base || !dladdr((void *)addr, &info) || !info.dli_fname || !*info.dli_fname) return 0;
    const char *slash = strrchr(info.dli_fname, '/');
    const char *leaf = slash ? slash + 1 : info.dli_fname;
    if (strlen(leaf) >= cap) return 0;
    strcpy(name, leaf);
    *base = (uintptr_t)info.dli_fbase;
    return 1;
}

// This process's private memory, in MB, from the anonymous resident size; -1 when unknown.
static double private_mb(void) {
    FILE *f = fopen("/proc/self/status", "r");
    if (!f) return -1;
    char line[160];
    unsigned long long kb;
    double result = -1;
    while (fgets(line, sizeof line, f))
        if (sscanf(line, "RssAnon: %llu kB", &kb) == 1) { result = (double)kb / 1024.0; break; }
    fclose(f);
    return result;
}

void plat_commit_info(double *proc_mb, double *used_mb, double *limit_mb) {
    double proc = private_mb(), used = -1, limit = -1;
    FILE *f = fopen("/proc/meminfo", "r");
    if (f) {
        char line[160];
        unsigned long long kb;
        while (fgets(line, sizeof line, f)) {
            if (sscanf(line, "CommitLimit: %llu kB", &kb) == 1) limit = (double)kb / 1024.0;
            else if (sscanf(line, "Committed_AS: %llu kB", &kb) == 1) used = (double)kb / 1024.0;
        }
        fclose(f);
    }
    if (proc_mb) *proc_mb = proc;
    if (used_mb) *used_mb = used;
    if (limit_mb) *limit_mb = limit;
}

// ---- plat_run_self ------------------------------------------------------------------------------

static void reap(pid_t pid, int *status) {
    pid_t r;
    do r = waitpid(pid, status, 0); while (r < 0 && errno == EINTR);
}

int plat_run_self(const char *env_name, const char *env_value, char *out, size_t cap, uint32_t timeout_ms) {
    if (!env_name || !*env_name || strchr(env_name, '=') || !env_value) return -1;
    if (out && cap) out[0] = 0;

    // The arguments of this process, NUL-separated.
    static char argbuf[16384];
    char *argv[256];
    int argc = 0;
    int cfd = open("/proc/self/cmdline", O_RDONLY | O_CLOEXEC);
    if (cfd < 0) return -1;
    size_t have = 0;
    for (;;) {
        const ssize_t r = read(cfd, argbuf + have, sizeof argbuf - 1 - have);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        have += (size_t)r;
    }
    close(cfd);
    argbuf[have] = 0;
    for (size_t i = 0; i < have && argc < 255; i += strlen(argbuf + i) + 1) argv[argc++] = argbuf + i;
    argv[argc] = NULL;
    char exe[4096];
    if (!argc || !plat_exe_path(exe, sizeof exe)) return -1;

    // A private copy of the environment with the one variable replaced: no setenv, so other threads are safe.
    size_t count = 0, name_len = strlen(env_name);
    while (environ && environ[count]) ++count;
    char **envp = calloc(count + 2, sizeof *envp);
    char *added = malloc(name_len + strlen(env_value) + 2);
    if (!envp || !added) { free(envp); free(added); return -1; }
    sprintf(added, "%s=%s", env_name, env_value);
    size_t n = 0;
    for (size_t i = 0; i < count; ++i)
        if (strncmp(environ[i], env_name, name_len) || environ[i][name_len] != '=') envp[n++] = environ[i];
    envp[n++] = added;
    envp[n] = NULL;

    int fds[2];
    if (pipe2(fds, O_CLOEXEC)) { free(envp); free(added); return -1; }
    const int fl = fcntl(fds[0], F_GETFL);
    if (fl < 0 || fcntl(fds[0], F_SETFL, fl | O_NONBLOCK)) {   // only our read end: the child's writes stay blocking
        close(fds[0]); close(fds[1]); free(envp); free(added);
        return -1;
    }
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, fds[1], 1);
    posix_spawn_file_actions_adddup2(&actions, fds[1], 2);
    pid_t pid = 0;
    const int spawn_error = posix_spawn(&pid, exe, &actions, NULL, argv, envp);
    posix_spawn_file_actions_destroy(&actions);
    close(fds[1]);
    free(envp);
    free(added);
    if (spawn_error) { close(fds[0]); return -1; }

    const uint64_t deadline = timeout_ms ? plat_now_ns() + (uint64_t)timeout_ms * 1000000u : 0;
    size_t len = 0;
    int status = 0, exited = 0, failed = 0;
    char sink[4096];

    // Reads what is available now into out (or discards it once out is full); returns bytes consumed.
    #define PUMP() do { \
        for (;;) { \
            const size_t room = out && cap && len < cap - 1 ? cap - 1 - len : 0; \
            const ssize_t got = read(fds[0], room ? out + len : sink, room ? room : sizeof sink); \
            if (got > 0) { len += room ? (size_t)got : 0; continue; } \
            if (got < 0 && errno == EINTR) continue; \
            break; \
        } } while (0)

    while (!exited) {
        PUMP();
        const pid_t w = waitpid(pid, &status, WNOHANG);
        if (w == pid) { exited = 1; break; }
        if (w < 0 && errno != EINTR) { failed = 1; exited = 1; break; }   // not proven to be our child: no signal
        const uint64_t now = plat_now_ns();
        if (deadline && now >= deadline) { kill(pid, SIGKILL); reap(pid, &status); exited = 1; break; }
        int wait_ms = 10;
        if (deadline) {
            const uint64_t left = (deadline - now + 999999u) / 1000000u;
            if (left < (uint64_t)wait_ms) wait_ms = (int)left;
        }
        struct pollfd p = {.fd = fds[0], .events = POLLIN};
        (void)poll(&p, 1, wait_ms);
    }
    if (!failed) PUMP();   // what was already buffered when it ended; a descendant holding the pipe cannot delay us
    #undef PUMP
    if (out && cap) out[len < cap ? len : cap - 1] = 0;
    close(fds[0]);
    if (failed) return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + (WIFSIGNALED(status) ? WTERMSIG(status) : 0);
}

#endif
