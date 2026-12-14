/* Independent Q9 system module. Exercise both pointer families, the GOT,
 * initialized storage, zero-fill, read-only constants and indirect calls. */
#include <stdint.h>

static uint32_t counter;
static uint32_t seed = 0x51390000;
static uint32_t *volatile value = &seed;
static const char *volatile label = "Q9";
static uint32_t next(void) { return *value + ++counter; }
static uint32_t (*volatile step)(void) = next;

__attribute__((section(".text.entry")))
uint32_t mod_entry(void *statics, void *globals)
{
    if (!statics || !globals || label[0] != 'Q' || label[1] != '9') return 0;
    return step();
}
