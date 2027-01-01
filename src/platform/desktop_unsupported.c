// Desktop integrations the PS4 build leaves out: vendor libraries, Discord's
// local socket, the shell, and starting other processes. Every call returns the
// failure value platform.h documents, so a consumer sees the feature as absent
// and never as having worked. Child processes (the shader worker), re-exec and
// font lookup are not decided here and stay unresolved.
#include "platform.h"
#include <stddef.h>

void *plat_lib_open(const char *name) { (void)name; return NULL; }
void *plat_lib_sym(void *lib, const char *name) { (void)lib; (void)name; return NULL; }
void plat_lib_error(char *out, size_t cap) {
    static const char text[] = "dynamic libraries are not supported";
    if (!out || !cap) return;
    size_t i = 0;
    for (; i + 1 < cap && text[i]; i++) out[i] = text[i];
    out[i] = '\0';
}

PlatIpc *plat_ipc_connect(const char *name) { (void)name; return NULL; }
int plat_ipc_read(PlatIpc *p, void *buf, size_t n, uint32_t ms) {
    (void)p; (void)buf; (void)n; (void)ms;
    return -1;
}
int plat_ipc_write(PlatIpc *p, const void *buf, size_t n) { (void)p; (void)buf; (void)n; return 0; }
void plat_ipc_close(PlatIpc *p) { (void)p; }

int plat_clipboard_set(const char *utf8) { (void)utf8; return 0; }
int plat_open_folder(const char *path) { (void)path; return 0; }
int plat_is_wine(void) { return 0; }
int plat_os_version(char *out, size_t cap) {
    if (out && cap) out[0] = '\0';
    return 0;
}
int plat_ngx_core_path(char *out, size_t cap) {
    if (out && cap) out[0] = '\0';
    return 0;
}
int plat_exe_dir_wide(wchar_t *out, size_t cap) {
    if (out && cap) out[0] = 0;
    return 0;
}

int plat_run_self(const char *env_name, const char *env_value, char *out, size_t cap, uint32_t timeout_ms) {
    (void)env_name; (void)env_value; (void)timeout_ms;
    if (out && cap) out[0] = '\0';
    return -1;
}
int plat_spawn(const char *const *argv, const char *cwd) { (void)argv; (void)cwd; return 0; }
int plat_restart(void) { return 0; }
// plat_restart never starts anything here, so no process has one to wait for.
int plat_restart_wait(uint32_t timeout_ms) { (void)timeout_ms; return 0; }
