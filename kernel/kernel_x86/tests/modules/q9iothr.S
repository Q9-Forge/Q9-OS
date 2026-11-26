//-------------------------------------------------------------------------------------------------
// File:         q9iothr.S
//
// Description:  Test module "q9iothr" (user state) for the thread fields of the I/O process
//               descriptor (Q9_IoProc.path_threads, exec_dir_thread, data_dir_thread). The main
//               thread opens a path, a second thread (service 25) opens another one, then the main
//               thread copies its I/O process descriptor (Q$CIOProc) and reports which thread
//               fields are set and whether the two paths name the same thread; it closes the
//               thread's path and looks again. With the parameter "d" the device is the RAM disk
//               "/r0" (modules rbf ram r0): the main thread changes its data directory, the second
//               thread its execution directory, and the directory thread fields are reported too.
//               Every step is reported on the kernel console ("q9iothr: <step> <error> <value>");
//               the exit status is the number of steps reached.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-26| 0.10| Initial version                                                          | afoe
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_svcnum.h"
#include "modmac.inc"

/* I/O calls and their packed blocks (Q9/x86). */
#define Q9_IO_CIOPROC    141
#define Q9_IO_CHGDIR     151
#define Q9_IO_CLOSE      152
#define Q9_IO_OPEN       159
#define OPEN_NAME    12         /* open, chgdir: u32 path name */
#define OPEN_MODE    16         /* u16 access mode */
#define OPEN_PATH    18         /* out: u32 path number */
#define OPEN_SIZE    22
#define CHGDIR_SIZE  18
#define CIOP_PROC    12         /* cioproc: u32 process ID */
#define CIOP_BUFFER  16         /* u32 buffer for the copy */
#define CIOP_COUNT   20         /* u32 bytes wanted */
#define CIOP_SIZE    24
#define CLOSE_PATH   12
#define CLOSE_SIZE   16
#define MODE_READ    1          /* access mode: read */
#define MODE_UPDATE  3          /* read and write */
#define MODE_EXEC    4          /* access mode bit: execution directory */
#define IOP_THREADS  0xB4       /* Q9_IoProc.path_threads[] */
#define IOP_DE_THR   0x134      /* Q9_IoProc.exec_dir_thread */
#define IOP_DD_THR   0x138      /* Q9_IoProc.data_dir_thread */
#define IOP_SIZE     0x14C      /* sizeof(Q9_IoProc) */
#define UNUSED_PATH  31         /* a local path that is not open */

/* Static data (EBX), shared with the second thread. */
#define ST_DONE      0          /* the thread has finished */
#define ST_ERR       4          /* its error */
#define ST_PATH      8          /* its path number */
#define ST_DIRS      12         /* 1: directories on the RAM disk ("d") */
#define ST_BLOCK     16         /* parameter block of the thread, 32 bytes */
#define ST_STACK     48         /* stack area of the thread */
#define STACK_SIZE   1024
#define ST_SIZE      (ST_STACK + STACK_SIZE)
#define TH_AREA      48         /* room for a thread create block */

/* Work area of the main thread on the stack (EDI). */
#define W_BLOCK      0          /* parameter block, 40 bytes */
#define W_PATH       40         /* path of the main thread */
#define W_RESULT     44         /* steps reached (exit status) */
#define W_PROCID     48         /* own process ID */
#define W_MSG        64         /* report line, 32 bytes */
#define W_IOP        96         /* copy of the I/O process descriptor, 332 bytes */
#define W_SIZE       432

    Q9X_MODHDR 1, 1, 0x80, 0, 1, ST_SIZE, 4096

mod_name:
    .asciz "q9iothr"
dev_t1:
    .asciz "/t1"
dev_r0:
    .asciz "/r0"
txt_prefix:
    .ascii "q9iothr: "
    .equ TXT_PREFIX_LEN, . - txt_prefix
// step names, 8 characters each
st_open:   .ascii "open    "
st_thcr:   .ascii "thcreate"
st_topen:  .ascii "t-open  "
st_ciop:   .ascii "cioproc "
st_rp0:    .ascii "thr-main"
st_rp1:    .ascii "thr-thrd"
st_rpsame: .ascii "thr-same"
st_rpfree: .ascii "thr-free"
st_dd:     .ascii "thr-data"
st_de:     .ascii "thr-exec"
st_ddsame: .ascii "dirsame "
st_closet: .ascii "close-t "
st_rp1cl:  .ascii "thr-clsd"
st_close:  .ascii "close   "
hex:       .ascii "0123456789abcdef"

    .balign 4
//-------------------------------------------------------------------------------------------------
// Function:     iocall
// Description:  Issue an I/O call with the block at EDI.
// Parameter:    EAX                              function code
//               EDX                              block size
//               EDI                              parameter block
// Return:       EAX - error code; ECX destroyed
//-------------------------------------------------------------------------------------------------
iocall:
    movw %ax, Q9X_PB_CODE(%edi)
    movw $Q9X_SVC_EDITION, Q9X_PB_EDITION(%edi)
    movl $0, Q9X_PB_ERROR(%edi)
    movl %edx, Q9X_PB_PARAMSIZE(%edi)
    movl %edi, %eax
    movl %edi, %ecx
    int $Q9X_SVC_VECTOR
    movl Q9X_PB_ERROR(%edi), %eax
    ret

//-------------------------------------------------------------------------------------------------
// Function:     name_call
// Description:  Q$Open or Q$ChgDir with a name and a mode, block at EDI.
// Parameter:    EAX                              function code
//               EDX                              name
//               ECX                              access mode
//               EBP                              block size
// Return:       EAX - error code; ECX - path number (Q$Open)
//-------------------------------------------------------------------------------------------------
name_call:
    movl %edx, OPEN_NAME(%edi)
    movw %cx, OPEN_MODE(%edi)
    movl $0, OPEN_PATH(%edi)
    movl %ebp, %edx
    call iocall
    movl OPEN_PATH(%edi), %ecx
    ret

//-------------------------------------------------------------------------------------------------
// Function:     report
// Description:  Print "q9iothr: <step> <error> <value>" on the kernel console, count the step.
// Parameter:    EAX                              error number of the step
//               EDX                              offset of the step name from "base"
//               ECX                              value shown after the error
//               ESI                              run address of "base"
// Return:       EAX - the error number of the step; other registers except ECX/EDX kept
//-------------------------------------------------------------------------------------------------
report:
    pushl %eax
    pushl %ebx
    pushl %ebp
    movl %eax, %ebp
    incl W_RESULT(%edi)
    leal W_MSG(%edi), %ebx
    pushl %ecx
    pushl %esi
    pushl %edi
    leal (txt_prefix - base)(%esi), %esi
    movl %ebx, %edi
    movl $TXT_PREFIX_LEN, %ecx
    rep movsb
    popl %edi
    popl %esi
    movl (%esi, %edx), %eax
    movl %eax, TXT_PREFIX_LEN(%ebx)
    movl 4(%esi, %edx), %eax
    movl %eax, TXT_PREFIX_LEN + 4(%ebx)
    popl %ecx
    leal TXT_PREFIX_LEN + 8(%ebx), %edx
    movl %ebp, %eax
    call hex2
    movb $' ', (%edx)
    incl %edx
    movl %ecx, %eax
    call hex2
    movb $'\n', (%edx)
    incl %edx
    subl %ebx, %edx
    Q9X_SVC Q9_SVC_Q9_CONWRITE, %ebx, %edx, $0, $0
    popl %ebp
    popl %ebx
    popl %eax
    ret

//-------------------------------------------------------------------------------------------------
// Function:     hex2
// Description:  Store the low byte of EAX as two hex digits.
// Parameter:    EAX                              value
//               EDX                              destination, advanced by 2
// Return:       Nothing; EAX destroyed
//-------------------------------------------------------------------------------------------------
hex2:
    pushl %ebx
    movl %eax, %ebx
    shrl $4, %eax
    andl $15, %eax
    movb (hex - base)(%esi, %eax), %al
    movb %al, (%edx)
    movl %ebx, %eax
    andl $15, %eax
    movb (hex - base)(%esi, %eax), %al
    movb %al, 1(%edx)
    addl $2, %edx
    popl %ebx
    ret

//-------------------------------------------------------------------------------------------------
// Function:     copy_iop
// Description:  Copy the own I/O process descriptor to W_IOP (Q$CIOProc).
// Parameter:    -
// Return:       EAX - error code; ECX, EDX destroyed
//-------------------------------------------------------------------------------------------------
copy_iop:
    movl W_PROCID(%edi), %edx
    movl %edx, CIOP_PROC(%edi)
    leal W_IOP(%edi), %edx
    movl %edx, CIOP_BUFFER(%edi)
    movl $IOP_SIZE, CIOP_COUNT(%edi)
    movl $Q9_IO_CIOPROC, %eax
    movl $CIOP_SIZE, %edx
    jmp iocall

//-------------------------------------------------------------------------------------------------
// Function:     nonzero
// Description:  Report whether a word of the copy is set (value 01) or 0 (value 00).
// Parameter:    ECX                              offset in the copy
//               EDX                              offset of the step name
// Return:       Nothing; EAX, ECX, EDX destroyed
//-------------------------------------------------------------------------------------------------
nonzero:
    cmpl $0, W_IOP(%edi, %ecx)
    setne %cl
    movzbl %cl, %ecx
    xorl %eax, %eax
    jmp report

//-------------------------------------------------------------------------------------------------
// Function:     same
// Description:  Report whether two words of the copy are equal and set (value 01), else 00.
// Parameter:    ECX                              offset of the first word in the copy
//               EAX                              offset of the second word in the copy
//               EDX                              offset of the step name
// Return:       Nothing; EAX, ECX, EDX destroyed
//-------------------------------------------------------------------------------------------------
same:
    movl W_IOP(%edi, %eax), %eax
    movl W_IOP(%edi, %ecx), %ecx
    cmpl %eax, %ecx
    jne 1f
    testl %ecx, %ecx
    jz 1f
    movl $1, %ecx
    xorl %eax, %eax
    jmp report
1:
    xorl %ecx, %ecx
    xorl %eax, %eax
    jmp report

//-------------------------------------------------------------------------------------------------
// Function:     thread
// Description:  Second thread: open the device (or change the execution directory with "d"),
//               keep error and path number in the static data, end with thread exit.
// Parameter:    EBX                              static data
// Return:       Never; ends with thread exit.
//-------------------------------------------------------------------------------------------------
thread:
    call 1f
1:
    popl %esi
    subl $(1b - base), %esi                     // run address of "base"
    leal ST_BLOCK(%ebx), %edi
    cmpl $0, ST_DIRS(%ebx)
    jne t_dirs
    leal (dev_t1 - base)(%esi), %edx
    movl $MODE_UPDATE, %ecx
    movl $OPEN_SIZE, %ebp
    movl $Q9_IO_OPEN, %eax
    call name_call
    jmp t_end
t_dirs:
    leal (dev_r0 - base)(%esi), %edx
    movl $(MODE_READ | MODE_EXEC), %ecx
    movl $CHGDIR_SIZE, %ebp
    movl $Q9_IO_CHGDIR, %eax
    call name_call
    xorl %ecx, %ecx
t_end:
    movl %eax, ST_ERR(%ebx)
    movl %ecx, ST_PATH(%ebx)
    movl $1, ST_DONE(%ebx)
    Q9X_SVC Q9_SVC_THEXIT, $0, $0, $0, $0

//-------------------------------------------------------------------------------------------------
// Function:     mod_entry
// Description:  Process entry: run the steps described in the file header.
// Parameter:    EAX                              fork parameter record
//               EBX                              static data
// Return:       Never; ends with Q$Exit.
//-------------------------------------------------------------------------------------------------
mod_entry:
    call base
base:
    popl %esi
    subl $W_SIZE, %esp
    movl %esp, %edi
    movl $0, W_RESULT(%edi)
    movl Q9X_FP_PROCID(%eax), %edx
    movl %edx, W_PROCID(%edi)
    movl $0, ST_DONE(%ebx)
    movl $0, ST_DIRS(%ebx)
    cmpl $0, Q9X_FP_PARSIZE(%eax)
    je main_open
    movl Q9X_FP_PARAMS(%eax), %edx
    cmpb $'d', (%edx)
    jne main_open
    movl $1, ST_DIRS(%ebx)

    // main thread: change the data directory to the RAM disk ("d"), else open /t1
    leal (dev_r0 - base)(%esi), %edx
    movl $MODE_READ, %ecx
    movl $CHGDIR_SIZE, %ebp
    movl $Q9_IO_CHGDIR, %eax
    call name_call
    xorl %ecx, %ecx
    movl %ecx, W_PATH(%edi)
    jmp main_report
main_open:
    leal (dev_t1 - base)(%esi), %edx
    movl $MODE_UPDATE, %ecx
    movl $OPEN_SIZE, %ebp
    movl $Q9_IO_OPEN, %eax
    call name_call
    movl %ecx, W_PATH(%edi)
main_report:
    movl $(st_open - base), %edx
    call report
    testl %eax, %eax
    jnz done

    // second thread (edition 1 block, stack in the static data)
    subl $TH_AREA, %esp
    movw $Q9_SVC_THCREATE, Q9X_PB_CODE(%esp)
    movw $1, Q9X_PB_EDITION(%esp)
    movl $40, Q9X_PB_PARAMSIZE(%esp)
    movl $0, Q9X_PB_ERROR(%esp)
    movl $0, Q9X_THC_ID(%esp)
    movl $0, Q9X_THC_PRIORITY(%esp)
    movl $0, Q9X_THC_FLAGS(%esp)
    leal (ST_STACK + STACK_SIZE)(%ebx), %edx
    movl %edx, Q9X_THC_STACK(%esp)
    leal (thread - base)(%esi), %edx
    movl %edx, Q9X_THC_ENTRY(%esp)
    movl $0, Q9X_THC_ARG(%esp)
    movl $0, Q9X_THC_TLS(%esp)
    movl %esp, %eax
    movl %esp, %ecx
    int $Q9X_SVC_VECTOR
    movl Q9X_PB_ERROR(%esp), %eax
    addl $TH_AREA, %esp
    xorl %ecx, %ecx
    movl $(st_thcr - base), %edx
    call report
    testl %eax, %eax
    jnz close_main

    // wait for the thread (at most 100 times 2 ticks)
    movl $100, %ebp
wait_thread:
    cmpl $0, ST_DONE(%ebx)
    jne thread_done
    Q9X_SVC Q9_SVC_SLEEP, $2, $0, $0, $0
    decl %ebp
    jnz wait_thread
thread_done:
    movl ST_ERR(%ebx), %eax
    movl ST_PATH(%ebx), %ecx
    movl $(st_topen - base), %edx
    call report

    // thread fields in the copy of the I/O process descriptor
    call copy_iop
    xorl %ecx, %ecx
    movl $(st_ciop - base), %edx
    call report
    testl %eax, %eax
    jnz close_thread
    cmpl $0, ST_DIRS(%ebx)
    jne look_dirs
    movl W_PATH(%edi), %ecx
    leal IOP_THREADS(, %ecx, 4), %ecx
    movl $(st_rp0 - base), %edx
    call nonzero
    movl ST_PATH(%ebx), %ecx
    leal IOP_THREADS(, %ecx, 4), %ecx
    movl $(st_rp1 - base), %edx
    call nonzero
    movl W_PATH(%edi), %ecx
    leal IOP_THREADS(, %ecx, 4), %ecx
    movl ST_PATH(%ebx), %eax
    leal IOP_THREADS(, %eax, 4), %eax
    movl $(st_rpsame - base), %edx
    call same
    movl $(IOP_THREADS + 4 * UNUSED_PATH), %ecx
    movl $(st_rpfree - base), %edx
    call nonzero
    jmp close_thread
look_dirs:
    movl $IOP_DD_THR, %ecx
    movl $(st_dd - base), %edx
    call nonzero
    movl $IOP_DE_THR, %ecx
    movl $(st_de - base), %edx
    call nonzero
    movl $IOP_DD_THR, %ecx
    movl $IOP_DE_THR, %eax
    movl $(st_ddsame - base), %edx
    call same
    jmp done

    // close the thread's path from the main thread, then look again
close_thread:
    cmpl $0, ST_DIRS(%ebx)
    jne done
    movl ST_PATH(%ebx), %ecx
    movl %ecx, CLOSE_PATH(%edi)
    movl $Q9_IO_CLOSE, %eax
    movl $CLOSE_SIZE, %edx
    call iocall
    xorl %ecx, %ecx
    movl $(st_closet - base), %edx
    call report
    call copy_iop
    movl ST_PATH(%ebx), %ecx
    leal IOP_THREADS(, %ecx, 4), %ecx
    movl $(st_rp1cl - base), %edx
    call nonzero
close_main:
    movl W_PATH(%edi), %ecx
    movl %ecx, CLOSE_PATH(%edi)
    movl $Q9_IO_CLOSE, %eax
    movl $CLOSE_SIZE, %edx
    call iocall
    xorl %ecx, %ecx
    movl $(st_close - base), %edx
    call report
done:
    movl W_RESULT(%edi), %ebx
    Q9X_EXIT %ebx

mod_end:
