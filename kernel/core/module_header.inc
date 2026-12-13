/*
 * Q9X_MODHDR
 * Emit the 88-byte Q9 module header at mod_start. The module must
 * define the labels mod_name, mod_entry and mod_end. Size and header
 * parity are fixed up after linking by modfix.
 *
 * Parameters:
 *   flat       - use the linked header section and let modfix supply size
 *                without a mod_end label
 *   type, lang - module type and language
 *   attr, rev  - attributes and revision
 *   edition    - edition number
 *   data       - static data size in bytes
 *   stack      - stack size in bytes
 *   excpt      - optional: offset of the "uninitialised trap" entry
 *   init, term - optional: offsets of the init and term routines of a
 *                trap handler
 */
.macro Q9X_MODHDR type, lang, attr, rev, edition, data, stack, excpt=0, init=0, term=0, flat=0
    .if \flat
    .section .text.q9head, "ax"
    .globl mod_start
    .hidden mod_start
    .else
    .text
    .global mod_start, mod_entry
    .endif
mod_start:
#ifndef Q9X_MODULE_SYNC
#define Q9X_MODULE_SYNC 0x4AFC
#endif
    .short Q9X_MODULE_SYNC                        /* 0x00 header field sync */
    .short 0x0002                        /* 0x02 header field sysrev */
    .if \flat
    .long 0 /* linked size supplied by modfix */
    .else
    .long mod_end - mod_start
    .endif
    .long 0                             /* 0x08 header field owner */
    .long mod_name - mod_start          /* 0x0C header field name */
    .short 0x0555                        /* 0x10 header field access */
    .short (\type << 8) | \lang          /* 0x12 header field tylan */
    .short (\attr << 8) | \rev           /* 0x14 header field attrev */
    .short \edition                      /* 0x16 header field edit */
    .long 0, 0, 0                       /* 0x18 needs, share, symbol */
    .long mod_entry - mod_start         /* 0x24 header field exec */
    .long \excpt                        /* 0x28 header field excpt */
    .long \data                         /* 0x2C header field data */
    .long \stack                        /* 0x30 header field stack */
    .long 0, 0                          /* 0x34 header field idata, header field idref */
    .long \init                         /* 0x3C header field init */
    .long \term                         /* 0x40 header field term */
    .fill 18, 1, 0                      /* 0x44 data bias, reserved */
    .short 0                             /* 0x56 header parity */
.endm
