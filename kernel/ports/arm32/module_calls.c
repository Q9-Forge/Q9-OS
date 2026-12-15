#include "system.h"
typedef uint32_t (*initializer)(void *);
uint32_t q9iox_kcall(void *b) { return arm_services()->call(b); }
uint32_t q9iox_initcall(void *pc,void *data) { return ((initializer)pc)(data); }
