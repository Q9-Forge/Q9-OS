/*-------------------------------------------------------------------------------------------------
 * File:         q9prog_x86.ld
 *
 * Description:  Linker script for pure Q9 x86 user-state program modules: merges header, text and
 *               read-only data into one flat position-independent image.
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
    .data : { *(.data .data.*) }
    .bss : { *(.bss .bss.* COMMON) }
    ASSERT(SIZEOF(.data) == 0 && SIZEOF(.bss) == 0, "programs must use per-instance state")
    /DISCARD/ : {
        *(.comment)
        *(.note.*)
        *(.eh_frame*)
    }
}
