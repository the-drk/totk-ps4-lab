#include "platform.h"
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main(void) {
    char text[8] = "stale";
    wchar_t wide[4] = L"old";
    CHECK(!plat_lib_open("vendor") && !plat_lib_sym(NULL, "symbol"));
    plat_lib_error(text, sizeof text);
    CHECK(!strcmp(text, "dynamic"));                // truncated and terminated
    plat_lib_error(NULL, 0);
    strcpy(text, "keep");
    plat_lib_error(text, 0);
    CHECK(!strcmp(text, "keep"));

    CHECK(!plat_ipc_connect("discord-ipc-0"));
    CHECK(plat_ipc_read(NULL, text, sizeof text, 0) == -1);
    CHECK(!plat_ipc_write(NULL, text, 1));
    plat_ipc_close(NULL);

    CHECK(!plat_clipboard_set("x") && !plat_open_folder("/") && !plat_is_wine());
    CHECK(!plat_os_version(text, sizeof text) && !text[0]);
    strcpy(text, "stale");
    CHECK(!plat_ngx_core_path(text, sizeof text) && !text[0]);
    CHECK(!plat_exe_dir_wide(wide, 4) && !wide[0]);

    strcpy(text, "stale");
    CHECK(plat_run_self("NAME", "1", text, sizeof text, 1) == -1 && !text[0]);
    const char *argv[] = {"program", NULL};
    CHECK(!plat_spawn(argv, "/") && !plat_restart() && !plat_restart_wait(0));
    puts("PASS desktop unsupported contract");
    return 0;
}
