/*-------------------------------------------------------------------------------------------------
 * File:         q9ioman_x86.ld
 *
 * Description:  Linker script of the x86 I/O manager module: header first, then code, constants
 *               and the GOT base used for PC-relative addressing, all from address 0. Writable
 *               data is not allowed (all state lives in the static storage of the module).
 * Owner:        cla / afoe
 * Version:      0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-11-25| 0.10| Initial version                                                          | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
ENTRY(mod_start)
SECTIONS
{
    . = 0;
    .text : {
        *(.text.q9head)
        *(.text .text.*)
        *(.rodata .rodata.*)
        *(.got.plt) *(.got)
    }
    .data : { *(.data .data.*) }
    .bss : { *(.bss .bss.* COMMON) }
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
ASSERT(SIZEOF(.data) == 0, "q9ioman_x86: writable data is not allowed in a module")
ASSERT(SIZEOF(.bss) == 0, "q9ioman_x86: zero-initialized data is not allowed in a module")
