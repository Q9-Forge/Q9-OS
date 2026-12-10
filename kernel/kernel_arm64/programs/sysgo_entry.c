/* Native module entry for the shared sysgo command. */
#include "abi.h"
#include <stdint.h>

extern int32_t q9sysgo_native(const char *parameters, uint32_t size);

int q9a_program(const char *parameters, const struct q9a_fork_params *startup)
{ return q9sysgo_native(parameters, startup->param_size); }
