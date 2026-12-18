// Legacy BIOS USB-HDD entry. The MBR reads the rest of this 16 KiB
// bootstrap from the firmware-selected drive, never a fixed disk number.
#include "e820.h"
.code16
.text
.globl _start
_start:
    ljmp $0, $start
start:
    cli
    xorw %ax, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movl $0x7c00, %esp
    cld
    sti
    movb %dl, drive
#ifdef Q9_INTERNAL
    movw $31, remaining
    call read_next
    // Verify stage two before running code from a FAT file that could move.
    movw $0x7e00, %si
    movw $15872, %cx
    movl $-1, %eax
1:  xorb (%si), %al
    incw %si
    movb $8, %bl
2:  shrl $1, %eax
    jnc 3f
    xorl $0xedb88320, %eax
3:  decb %bl
    jnz 2b
    loop 1b
    notl %eax
    cmpl expected, %eax
    jne disk_error
    jmp stage2

// Consume the installer-verified sector runs in order. No write service.
read_next:
    movw cursor, %bx
    cmpw $runs_end, %bx
    jae disk_error
    movl (%bx), %eax
    movl %eax, lba
    movw 4(%bx), %ax
    testw %ax, %ax
    jz disk_error
    cmpw remaining, %ax
    jbe 1f
    movw remaining, %ax
1:  movw %ax, count
    subw %ax, remaining
    movzwl %ax, %eax
    addl %eax, (%bx)
    subw %ax, 4(%bx)
    jnz 2f
    addw $6, cursor
2:  pushw %ax
    call read
    popw %ax
    shlw $9, %ax
    addw %ax, buffer
    cmpw $0, remaining
    jne read_next
    ret
#else
    call read
    jmp stage2
#endif
read:
    movb drive, %dl
    movw $packet, %si
    movb $0x42, %ah
    int $0x13
    jc disk_error
    ret
disk_error:
    movw $disk_msg, %si
fatal:
    call print
1:  cli
    hlt
    jmp 1b
print:
    cld
    lodsb
    testb %al, %al
    jz 1f
    movw $7, %bx
    movb $14, %ah
    int $0x10
    jmp print
1:  ret
#ifdef Q9_INTERNAL
disk_msg: .asciz "Q9 SSD read/CRC error"
#else
disk_msg: .asciz "Q9 USB read failed"
#endif
drive: .byte 0
.balign 4
packet:
    .byte 16, 0
count: .word 31
buffer: .word 0x7e00, 0
lba: .quad 1
#ifdef Q9_INTERNAL
remaining: .word 0
cursor: .word runs
.org 252
expected: .long 0
runs: .space 180
runs_end:
.ascii "Q9HD"
#endif
.org 446
    // Active, private data partition covering the 8 MiB image after MBR.
    .byte 0x80,0,2,0,0xda,0xfe,0xff,0xff
    .long 1,16383
.org 510
    .word 0xaa55
stage2:
    movw $3, %ax  // BIOS 80x25 color text mode for scpc
    int $0x10
#if Q9_BOOT_DEBUG
    movw $banner, %si
    call print
#endif

    // Collect E820 before touching extended RAM. Older BIOSes return
    // 20 bytes, leaving the default enabled attribute in place.
    xorl %ebx, %ebx
    movw $RAW_MAP, %di
next_range:
    cmpw $RAW_END, %di
    jae mem_error
    movl $1, %es:20(%di)
    movl $0xe820, %eax
    movl $0x534d4150, %edx
    movl $24, %ecx
    pushw %di
    int $0x15
    popw %di
    jc map_done
    cmpl $0x534d4150, %eax
    jne mem_error
    cmpl $20, %ecx
    jb mem_error
    cmpl $24, %ecx
    jae 1f
    movl $1, %es:20(%di)
1:  addw $24, %di
    testl %ebx, %ebx
    jnz next_range
map_done:
    movzwl %di, %eax
    subl $RAW_MAP, %eax
    xorl %edx, %edx
    movl $24, %ecx
    divl %ecx
    cld
    subl $4, %esp
    pushl $MB_MAP
    pushl %eax
    pushl $RAW_MAP
    calll q9_e820_map
    addl $16, %esp
    movl %eax, map_length
    testl %eax, %eax
    jnz load
mem_error:
    movw $mem_msg, %si
    jmp fatal

    // cdecl -m16 helpers. Keep all BIOS I/O below the real-mode 64 KiB limit.
.globl sectors, move_block, display, loader_entry, module_end
sectors:
    pushal
#ifdef Q9_INTERNAL
    movw 40(%esp), %ax
    movw %ax, remaining
    movl $0x1000, buffer
    call read_next
    clc
    jmp bios_result
#else
    movl 36(%esp), %eax
    movl %eax, lba
    movw 40(%esp), %ax
    movw %ax, count
    movl $0x1000, buffer
    movb drive, %dl
    movw $packet, %si
    movw $0x4200, %ax
    cmpb $0, 44(%esp)
    je 1f
    movb $0x43, %ah
1:  int $0x13
    jmp bios_result
#endif

move_block:
    pushal
    movl 36(%esp), %eax
    shll $14, %eax
    addl $0x200000, %eax
    movw %ax, dest+2
    shrl $16, %eax
    movb %al, dest+4
    movw $move_table, %si
    movw $0x2000, %cx
    movw $0x8700, %ax
    int $0x15
bios_result:
    popal
    sbbl %eax, %eax
    incl %eax
    cld
    retl

display:
    pushal
    movw 36(%esp), %si
    call print
    popal
    retl
load:
    calll serial_boot
    testl %eax, %eax
    jnz 1f
    movw $invalid, %si
    jmp fatal
1:
    movw $ready, %si
    call print
    calll video_init
    cli
    inb $0x92, %al
    orb $2, %al
    andb $0xfe, %al
    outb %al, $0x92
    lgdt gdtr
    movl %cr0, %eax
    orl $1, %eax
    movl %eax, %cr0
    ljmpl $8, $protected
// Copy the far mode list before another BIOS call can overwrite it.
.globl vbe_list, vbe_query, vbe_set, map_length, video_request
vbe_list:
    pushal
    movw $0x1000, %di
    movl $0x32454256, (%di) // VBE2
    movw $0x4f00, %ax
    int $0x10
    cmpw $0x004f, %ax
    jne video_fail
    cmpl $0x41534556, 0x1000
    jne video_fail
    cmpw $0x0200, 0x1004
    jb video_fail
    pushw %ds
    ldsw 0x100e, %si
    movw $0x5200, %di
    movw $256, %cx
    cld
1:  lodsw
    stosw
    cmpw $0xffff, %ax
    loopne 1b
    popw %ds
    jmp video_ok
vbe_query:
    pushal
    movw 36(%esp), %cx
    movw $0x5400, %di
    movw $0x4f01, %ax
    int $0x10
    cmpw $0x004f, %ax
    je video_ok
    jmp video_fail
vbe_set:
    pushal
    movw 36(%esp), %bx
    orw $0x4000, %bx
    movw $0x4f02, %ax
    int $0x10
    cmpw $0x004f, %ax
    je video_ok
    movw $3, %ax
    int $0x10
video_fail:
    popal
    cld
    xorl %eax, %eax
    retl
video_ok:
    popal
    cld
    movl $1, %eax
    retl
video_request: .long 0
.code32
protected:
    movw $16, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss
    movl $0x7c00, %esp
    movl $0x2badb002, %eax
    movl $info, %ebx
    movl loader_entry, %edx
    jmp *%edx

.balign 8
move_table:
    .space 16
    .quad 0x000093001000ffff
dest:
    .quad 0x000093200000ffff
    .space 16
gdt:
    .quad 0, 0x00cf9a000000ffff, 0x00cf92000000ffff
gdtr:
    .word 23
    .long gdt
.balign 4
info:
    .long 0x48,0,0,0,0,1,module,0,0,0,0
map_length: .long 0,MB_MAP
module:
    .long 0x410000
module_end: .long 0,0,0
loader_entry: .long 0
#ifdef Q9_INTERNAL
banner: .asciz "Q9 x86 - internal disk boot\r\n"
invalid: .asciz "Q9: bad disk image"
#else
banner: .asciz "Q9 x86 - loading USB image into RAM...\r\n"
#endif
ready: .asciz "Q9Boot - local console and COM1, 115200 8N1\r\n"
mem_msg: .asciz "Q9 BIOS memory error"
#ifndef Q9_INTERNAL
invalid: .asciz "Q9: no valid USB image"
#endif
