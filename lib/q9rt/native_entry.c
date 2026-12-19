/* Pass the parameter bytes from the native process record to session programs. */
#include "abi.h"
#include "q9rt.h"

int q9a_program(const char *parameters, const struct q9a_fork_params *startup)
{
    uint32_t size=startup->param_size;
#ifdef Q9_PLAIN_ARGUMENTS
    /* q9_mkparam appends the environment and argv tables after the line. */
    uint32_t n=0;
    while(n<size && parameters[n] && parameters[n]!='\r') ++n;
    size=n;
#endif
    return q9_main_native(parameters, size);
}
