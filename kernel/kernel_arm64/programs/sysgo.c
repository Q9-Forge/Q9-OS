/* Initial user process: announce the system and supervise the console shell. */
#include "user.h"

int q9a_program(const char *parameters, const struct q9a_fork_params *startup)
{
    (void)parameters;
    (void)startup;
    put("\r\n"
        "  Q9 Operating System\r\n"
        "  ARM64\r\n"
        "\r\n");
#if !defined(Q9A_BOARD_PI400) || defined(Q9A_SD_BOOT)
    struct q9a_directories directories;
    char execution[256];
    if (!call(Q9A_DIRECTORIES,(uintptr_t)&directories,0).value) {
        size_t n=length(directories.data);
        if(n+6<=sizeof(execution)) {
            for(size_t i=0;i<n;i++) execution[i]=directories.data[i];
            const char suffix[]="/CMDS";
            for(size_t i=0;i<sizeof(suffix);i++) execution[n+i]=suffix[i];
            if(call(Q9A_I_CHDIR,(uintptr_t)execution,Q9A_MODE_EXEC).value<0) {
                put("sysgo: cannot select "); put(execution); put("\r\n");
            }
        }
    }
#endif
    for (;;) {
        struct result child = fork_program_paths("q9sh", "", 3);
        if (child.value < 0) {
            put("sysgo: cannot start q9sh; retrying\r\n");
            (void)call(Q9A_SLEEP, 101, 0);
            continue;
        }
        while (call(Q9A_WAIT, (uint64_t)child.value, 0).value != child.value)
            (void)call(Q9A_YIELD, 0, 0);
    }
}
