/* Native module entry for the shared q9sh command. */
#include "abi.h"
#include <stdint.h>
extern int32_t q9sh_native(const char *parameters, uint32_t size);
int q9a_program(const char *parameters, const struct q9a_fork_params *startup)
{ return q9sh_native(parameters, startup->param_size); }
