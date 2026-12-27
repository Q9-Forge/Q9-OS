#include <programs/user.h>
#include "q9help.h"

extern void q9a_spin(void) __attribute__((noreturn));

int q9a_program(const char *args, const struct q9a_fork_params *startup)
{
    if (startup && q9_help_requested(args, startup->param_size)) {
        put("Usage: spin\rPurpose: Run the CPU context-switch test.\r");
        return 0;
    }
    q9a_spin();
}
