/* Both relocated and in-place managers expose the same service table. */
fm_common:
    pushl %ebp
    movl %esp, %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    pushl 8(%ebp)                       /* arg 4: Q9_PathCom * or Q9_DevList * */
    pushl %eax                          /* arg 3: parameter block */
    pushl %ecx                          /* arg 2: Q9_FM_* index */
    pushl %ebx                          /* arg 1: manager state */
    call FM_DISPATCH
    addl $16, %esp
    popl %edi
    popl %esi
    popl %ebx
    popl %ebp
    ret

.macro FM_STUB idx
fm_stub_\idx:
    movl $\idx, %ecx
    jmp fm_common
.endm

    FM_STUB 0
    FM_STUB 1
    FM_STUB 2
    FM_STUB 3
    FM_STUB 4
    FM_STUB 5
    FM_STUB 6
    FM_STUB 7
    FM_STUB 8
    FM_STUB 9
    FM_STUB 10
    FM_STUB 11
    FM_STUB 12
    FM_STUB 13
    FM_STUB 14
    FM_STUB 15

    .balign 4
stub_offsets:
    .long fm_stub_0  - mod_start
    .long fm_stub_1  - mod_start
    .long fm_stub_2  - mod_start
    .long fm_stub_3  - mod_start
    .long fm_stub_4  - mod_start
    .long fm_stub_5  - mod_start
    .long fm_stub_6  - mod_start
    .long fm_stub_7  - mod_start
    .long fm_stub_8  - mod_start
    .long fm_stub_9  - mod_start
    .long fm_stub_10 - mod_start
    .long fm_stub_11 - mod_start
    .long fm_stub_12 - mod_start
    .long fm_stub_13 - mod_start
    .long fm_stub_14 - mod_start
    .long fm_stub_15 - mod_start

#ifdef FM_KCALL
#include "q9k_osglob.h"
    .globl FM_KCALL
    .hidden FM_KCALL
FM_KCALL:
    pushl %ebx
    movl 8(%esp), %eax
    movl %fs:0, %ebx
    call *Q9X_OG_SYSCALL(%ebx)
    popl %ebx
    ret
#endif

#ifdef FM_DRIVER_INIT
    .globl FM_DRIVER_INIT
    .hidden FM_DRIVER_INIT
FM_DRIVER_INIT:
    pushl %ebp
    movl %esp, %ebp
    pushl %ebx
    pushl %ecx
    pushl %edx
    pushl %esi
    pushl %edi
    movl 12(%ebp), %ebx
    call *8(%ebp)
    leal -20(%ebp), %esp
    popl %edi
    popl %esi
    popl %edx
    popl %ecx
    popl %ebx
    popl %ebp
    ret
#endif
