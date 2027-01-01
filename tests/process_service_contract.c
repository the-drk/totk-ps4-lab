#include "platform.h"
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static void check(int ok) { if (!ok) abort(); }
int main(void) {
    check(plat_process_id() == (uint32_t)getpid());
    check(!plat_setenv(NULL, "value") && !plat_setenv("", "value"));
    check(!plat_setenv("invalid=name", "value"));
    char name[80];
    check(snprintf(name, sizeof(name), "RPL_PROCESS_TEST_%u", plat_process_id()) > 0);
    check(plat_setenv(name, "first") && !strcmp(getenv(name), "first"));
    char value[16] = {0};
    check(!plat_getenv(NULL, value, sizeof(value)) && !plat_getenv("", value, sizeof(value)));
    check(!plat_getenv(name, NULL, sizeof(value)) && !plat_getenv(name, value, 0));
    check(!plat_getenv("RPL_UNSET_ENV_VAR_TEST", value, sizeof(value)));
    check(plat_getenv(name, value, sizeof(value)) == 5 && !strcmp(value, "first"));
    check(!plat_getenv(name, value, 5)); // Missing NUL room must fail.
    check(plat_getenv(name, value, 6) == 5 && !strcmp(value, "first"));
    check(plat_setenv(name, "") && !plat_getenv(name, value, sizeof(value)));
    check(plat_setenv(name, "second") && !strcmp(getenv(name), "second"));
    check(plat_getenv(name, value, sizeof(value)) == 6 && !strcmp(value, "second"));
    check(plat_setenv(name, NULL) && !getenv(name) && !plat_getenv(name, value, sizeof(value)));
    uint64_t up_before = plat_process_uptime_ns();
    uint64_t before = plat_process_cpu_ns();
    volatile uint64_t work = 1;
    for (unsigned i = 0; i < 1000000; ++i) work = work * 1664525 + 1013904223;
    uint64_t after = plat_process_cpu_ns();
    uint64_t up_after = plat_process_uptime_ns();
    check(before && after >= before && work);
    check(up_after >= up_before && up_after > 0);
    check(plat_random(NULL, 0) == 1);
    check(!plat_random(NULL, 16));
    uint8_t r1[512] = {0}, r2[512] = {0};
#ifdef __linux__
    check(plat_random(r1, sizeof(r1)) == 1);
    check(plat_random(r2, sizeof(r2)) == 1);
    check(memcmp(r1, r2, sizeof(r1)) != 0);
    check(plat_setenv("LC_ALL", NULL));
    check(plat_setenv("LC_MESSAGES", "ja_JP.UTF-8@euro"));
    check(plat_setenv("LC_TIME", "en_GB.UTF-8"));
    const char *ui = plat_ui_language();
    const char *loc = plat_user_locale();
    check(ui && !strcmp(ui, "ja-JP") && plat_ui_language() == ui);
    check(loc && !strcmp(loc, "en-GB") && plat_user_locale() == loc);
    char spath[256] = {0};
    check(!plat_stderr_path(NULL, sizeof(spath)) && !plat_stderr_path(spath, 1));
    int saved_err = dup(STDERR_FILENO);
    check(saved_err >= 0);
    int pfd[2];
    check(pipe(pfd) == 0);
    check(dup2(pfd[1], STDERR_FILENO) == STDERR_FILENO);
    check(!plat_stderr_path(spath, sizeof(spath)));
    close(pfd[0]);
    close(pfd[1]);
    char tmpl[] = "/tmp/rpl-stderr-XXXXXX";
    int tfd = mkstemp(tmpl);
    check(tfd >= 0);
    check(dup2(tfd, STDERR_FILENO) == STDERR_FILENO);
    check(plat_stderr_path(spath, sizeof(spath)) == 1 && !strcmp(spath, tmpl));
    check(!plat_stderr_path(spath, strlen(tmpl))); // Missing NUL room must fail.
    check(dup2(saved_err, STDERR_FILENO) == STDERR_FILENO);
    close(saved_err);
    close(tfd);
    unlink(tmpl);
#else
#ifdef __ORBIS__
    check(plat_random(r1, sizeof(r1)) == 1);
    check(plat_random(r2, sizeof(r2)) == 1);
#else
    check(plat_random(r1, sizeof(r1)) == 0);
    check(plat_random(r2, 1) == 0);
#endif
    check(plat_ui_language()[0] == '\0');
    check(plat_user_locale()[0] == '\0');
    char spath[64] = {0};
    check(!plat_stderr_path(spath, sizeof(spath)));
#endif
    char temp[64];
    check(!plat_temp_dir(NULL, sizeof temp) && !plat_temp_dir(temp, 0));
#ifdef LAB_TEMP_ROOT
    // The fixed-root branch used on the console, pointed at a local directory.
    for (int i = 0; i < 2; ++i)
        check(plat_temp_dir(temp, sizeof temp) && !strcmp(temp, LAB_TEMP_ROOT "/tmp"));
    check(!plat_temp_dir(temp, strlen(LAB_TEMP_ROOT "/tmp")));
    check(!rmdir(LAB_TEMP_ROOT "/tmp"));
    FILE *blocker = fopen(LAB_TEMP_ROOT "/tmp", "w");
    check(blocker && !fclose(blocker));
    check(!plat_temp_dir(temp, sizeof temp)); // A file in the way must fail.
    check(!unlink(LAB_TEMP_ROOT "/tmp"));
    check(!symlink(".", LAB_TEMP_ROOT "/tmp"));
    check(!plat_temp_dir(temp, sizeof temp));
    check(!unlink(LAB_TEMP_ROOT "/tmp") && !rmdir(LAB_TEMP_ROOT));
#else
    check(!setenv("TMPDIR", "/var/tmp//", 1));
    check(plat_temp_dir(temp, sizeof temp) && !strcmp(temp, "/var/tmp"));
    check(!plat_temp_dir(temp, strlen("/var/tmp")));
    check(!setenv("TMPDIR", "/", 1) && plat_temp_dir(temp, sizeof temp) && !strcmp(temp, "/"));
    check(!unsetenv("TMPDIR") && plat_temp_dir(temp, sizeof temp) && !strcmp(temp, "/tmp"));
#endif
    puts("PASS temporary directory");
    puts("PASS process identity, env, CPU/uptime clocks, random, locale and stderr path validation");
    return 0;
}
