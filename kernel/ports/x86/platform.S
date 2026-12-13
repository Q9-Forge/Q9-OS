/* x86 PC platform operations, loaded and bound as the Q9 system module
 * "platform". Its code has no external references or platform shims. */
#include "module_header.inc"
#include "../../paramblock/q9k_port_api.h"

    Q9X_MODHDR 0x0C, 1, 0xA0, 0, 1, 0, 0

mod_entry:
    /* cdecl: fill Q9X86_PlatformOps * at 4(%esp). */
    movl 4(%esp), %eax
    call 1f
1:  popl %edx
    subl $(1b - mod_start), %edx
    movl $2, 0(%eax)
    movl $28, 4(%eax)
    leal (pic_init - mod_start)(%edx), %ecx
    movl %ecx, 8(%eax)
    leal (pic_unmask - mod_start)(%edx), %ecx
    movl %ecx, 12(%eax)
    leal (pic_eoi - mod_start)(%edx), %ecx
    movl %ecx, 16(%eax)
    leal (pit_init - mod_start)(%edx), %ecx
    movl %ecx, 20(%eax)
    leal (reset - mod_start)(%edx), %ecx
    movl %ecx, 24(%eax)
    xorl %eax, %eax
    ret

pic_init:
    movb $0x11, %al
    outb %al, $0x20
    outb %al, $0x80
    outb %al, $0xA0
    outb %al, $0x80
    movb $Q9X_VEC_IRQ_BASE, %al
    outb %al, $0x21
    outb %al, $0x80
    movb $(Q9X_VEC_IRQ_BASE + 8), %al
    outb %al, $0xA1
    outb %al, $0x80
    movb $0x04, %al
    outb %al, $0x21
    outb %al, $0x80
    movb $0x02, %al
    outb %al, $0xA1
    outb %al, $0x80
    movb $0x01, %al
    outb %al, $0x21
    outb %al, $0x80
    outb %al, $0xA1
    outb %al, $0x80
    movb $0xFF, %al
    outb %al, $0x21
    outb %al, $0xA1
    ret

pic_unmask:
    movb 4(%esp), %cl
    cmpb $16, %cl
    jae 2f
    cmpb $8, %cl
    jb 1f
    subb $8, %cl
    movb $1, %ah
    shlb %cl, %ah
    notb %ah
    movw $0xA1, %dx
    inb %dx, %al
    andb %ah, %al
    outb %al, %dx
    movb $2, %cl
1:  movw $0x21, %dx
    inb %dx, %al
    movb $1, %ah
    shlb %cl, %ah
    notb %ah
    andb %ah, %al
    outb %al, %dx
    ret
2:  ret

pic_eoi:
    cmpb $8, 4(%esp)
    jb 1f
    movw $0xA0, %dx
    movb $0x20, %al
    outb %al, %dx
1:  movw $0x20, %dx
    movb $0x20, %al
    outb %al, %dx
    ret

pit_init:
    movl $1193182, %eax
    xorl %edx, %edx
    divl 4(%esp)
    pushl %eax
    movw $0x43, %dx
    movb $0x36, %al
    outb %al, %dx
    popl %eax
    movw $0x40, %dx
    outb %al, %dx
    movb %ah, %al
    outb %al, %dx
    ret

/* Try the chipset reset register, then the keyboard controller. */
reset:
    pushfl
    cli
    movw $0xcf9, %dx
    movb $2, %al
    outb %al, %dx
    movb $6, %al
    outb %al, %dx
    movl $65536, %ecx
1:  inb $0x64, %al
    testb $2, %al
    jz 2f
    loop 1b
    jmp failed
2:  movb $0xfe, %al
    outb %al, $0x64
failed:
    popfl
    ret

    .global mod_name, mod_end
mod_name:
    .asciz "platform"
mod_end:
