//-------------------------------------------------------------------------------------------------
// File:         q9x86_gdt.c
//
// Description:  Flat global descriptor table (ring 0 and ring 3 segments) and the single task
//               state segment.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-25| 0.11| Named constants for GDT, PIC, PIT and UART values                        | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_cpu.h"
#include "q9x86_string.h"

/* The kernel uses entries 0..7. The rest stays empty for system-state
 * modules that enter their own descriptors (the video BIOS trap
 * handler puts task state segments from selector 0x40 on). The table is
 * loaded with limit 0xFFFF. */
#define GDT_ENTRIES 256

/* One 8-byte segment descriptor. */
typedef struct __attribute__((packed)) {
    uint16_t limit_low;
    uint16_t base_low;
    uint8_t base_mid;
    uint8_t access;
    uint8_t granularity;        /* flags (high nibble) + limit 19:16 */
    uint8_t base_high;
} GdtEntry;

/* Operand of LGDT. */
typedef struct __attribute__((packed)) {
    uint16_t limit;
    uint32_t base;
} GdtPointer;

/* 32-bit task state segment; only ss0/esp0 and the I/O map base are used. */
typedef struct __attribute__((packed)) {
    uint32_t link;
    uint32_t esp0, ss0;
    uint32_t esp1, ss1;
    uint32_t esp2, ss2;
    uint32_t cr3, eip, eflags;
    uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi;
    uint32_t es, cs, ss, ds, fs, gs;
    uint32_t ldt;
    uint16_t trap;
    uint16_t iomap_base;
} Tss;

static GdtEntry gdt[GDT_ENTRIES];
static GdtPointer gdt_pointer;
static Tss tss;

/* The only word of the system-globals segment: FS:[0] reads it. */
static uint32_t sysglob_cell;

extern uint8_t Q9X_BootStackTop[];

/* Access bytes: present, privilege level, code or data, readable or writable. */
#define ACC_KCODE   0x9AU   /* ring 0 code, readable */
#define ACC_KDATA   0x92U   /* ring 0 data, writable */
#define ACC_UCODE   0xFAU   /* ring 3 code, readable */
#define ACC_UDATA   0xF2U   /* ring 3 data, writable */
#define ACC_TSS     0x89U   /* available 32-bit TSS */

/* Flags (high nibble of the granularity byte). */
#define FLG_PAGES32 0xC0U   /* limit in 4 KiB pages, 32-bit segment */
#define FLG_BYTES32 0x40U   /* limit in bytes, 32-bit segment */
#define FLG_NONE    0x00U
#define LIMIT_4GB   0xFFFFFU /* largest limit (in pages: 4 GiB) */

//-------------------------------------------------------------------------------------------------
// Function:     gdt_set
// Description:  Encode one descriptor.
// Parameter:    int index                        descriptor number
//               uint32_t base                    segment base
//               uint32_t limit                   segment limit
//               uint8_t access                   access byte
//               uint8_t flags                    granularity and size flags
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void gdt_set(int index, uint32_t base, uint32_t limit,
                    uint8_t access, uint8_t flags)
{
    gdt[index].limit_low = (uint16_t)(limit & 0xFFFFU);
    gdt[index].base_low = (uint16_t)(base & 0xFFFFU);
    gdt[index].base_mid = (uint8_t)((base >> 16) & 0xFFU);
    gdt[index].access = access;
    gdt[index].granularity = (uint8_t)(((limit >> 16) & 0x0FU) | (flags & 0xF0U));
    gdt[index].base_high = (uint8_t)(base >> 24);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_GdtInit
// Description:  Build the GDT (TSS, system and user code/data at the selector values of
//               q9x86_sel.h), load it and load the task register.
// Parameter:    void                             no parameter
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_GdtInit(void)
{
    memset(&tss, 0, sizeof(tss));
    tss.ss0 = Q9X_SEL_KDATA;
    tss.esp0 = (uint32_t)Q9X_BootStackTop;
    tss.iomap_base = (uint16_t)sizeof(tss);     /* no I/O permission map */

    /* Entries 0 and 2 stay null descriptors (.bss is zero). */
    gdt_set(Q9X_SEL_SYSGLOB >> 3, (uint32_t)&sysglob_cell,
            (uint32_t)sizeof(sysglob_cell) - 1U, ACC_KDATA, FLG_BYTES32);
    gdt_set(Q9X_SEL_TSS >> 3, (uint32_t)&tss, (uint32_t)sizeof(tss) - 1U,
            ACC_TSS, FLG_NONE);
    gdt_set(Q9X_SEL_KCODE >> 3, 0U, LIMIT_4GB, ACC_KCODE, FLG_PAGES32); /* ring 0 code */
    gdt_set(Q9X_SEL_UCODE >> 3, 0U, LIMIT_4GB, ACC_UCODE, FLG_PAGES32); /* ring 3 code */
    gdt_set(Q9X_SEL_UDATA >> 3, 0U, LIMIT_4GB, ACC_UDATA, FLG_PAGES32); /* ring 3 data */
    gdt_set(Q9X_SEL_KDATA >> 3, 0U, LIMIT_4GB, ACC_KDATA, FLG_PAGES32); /* ring 0 data */

    gdt_pointer.limit = (uint16_t)(sizeof(gdt) - 1U);
    gdt_pointer.base = (uint32_t)gdt;
    Q9X_GdtLoad(&gdt_pointer, Q9X_SEL_TSS);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_TssSetKernelStack
// Description:  Set the stack the CPU switches to on a ring 3 -> ring 0 transition.
// Parameter:    uint32_t esp0                    top of the kernel stack of the running process
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_TssSetKernelStack(uint32_t esp0)
{
    tss.esp0 = esp0;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_GdtSetSysGlobals
// Description:  Publish the address of the system globals: system modules find it by reading
//               FS:[0] in system state.
// Parameter:    uint32_t address                 address of the system globals block
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_GdtSetSysGlobals(uint32_t address)
{
    sysglob_cell = address;
}
