#include "module_calls.h"
uint32_t q9iox_kcall(void *block) { return q9e_kcall(block); }
uint32_t q9iox_initcall(void *entry,void *globals)
{ return ((uint32_t(*)(void *))q9e_code((uintptr_t)entry))(globals); }
uint32_t q9iox_fmcall(void *entry,void *globals,void *block,void *arg)
{ return ((uint32_t(*)(void *,void *,void *))q9e_code((uintptr_t)entry))(globals,block,arg); }
