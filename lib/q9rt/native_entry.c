/* Pass the parameter bytes from the native process record to session programs. */
#include "abi.h"
#include "q9rt.h"

int q9a_program(const char *parameters, const struct q9a_fork_params *startup)
{
    return q9_main_native(parameters, startup->param_size);
}
