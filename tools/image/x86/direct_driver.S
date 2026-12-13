/* Direct C driver entry. The loader creates a private PIC instance. */
#include "module_header.inc"
    Q9X_MODHDR 0x0e, 1, 0xa0, 0, 1, static_size, 8192
mod_name:
    .asciz Q9X_MODULE_NAME
    .balign 4
mod_entry:
    jmp q9a_driver_dispatch
mod_end:
