/* x86 loader compatibility header. The handoff ABI is shared. */
#include "../kernel_common/q9x86_boot.h"
struct q9x_boot_handoff *Q9X_LoaderPrepare(uint32_t, uint32_t);
