/*-------------------------------------------------------------------------------------------------
 * File:         q9rbf_x86.ld
 *
 * Description:  Linker script for the x86 RBF file manager rbf32: flat position-independent image.
 * Owner:        gud / afoe
 * Version:      0.11
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-07| 0.10| Initial version for pure Q9 x86 image (step 2)                           | gud
 * 26-12-13| 0.11| Module name rbf32                                                        | cla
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
