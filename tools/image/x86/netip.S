#include "module_header.inc"
    Q9X_MODHDR 0x0c, 1, 0xa0, 0, 1, static_size, 8192
mod_name:
    .asciz Q9X_MODULE_NAME
    .balign 4
mod_entry:
    jmp netip_entry
mod_end:
