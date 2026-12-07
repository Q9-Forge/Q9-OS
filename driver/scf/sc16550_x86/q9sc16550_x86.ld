/*-------------------------------------------------------------------------------------------------
 * File:         q9sc16550_x86.ld
 *
 * Description:  Linker script for the x86 16550 UART SCF driver: merges text and read-only data
 *               into one flat position-independent image starting with the Q9 module header.
 * Owner:        gud / afoe
 * Version:      0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-07| 0.10| Initial version for pure Q9 x86 image                                    | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

ENTRY(mod_start)

SECTIONS {
    . = 0;
    .text : {
        *(.text.q9head)
        *(.text .text.*)
        *(.rodata .rodata.*)
    }
    /DISCARD/ : {
        *(.comment)
        *(.note.*)
        *(.eh_frame*)
    }
}
