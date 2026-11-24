//-------------------------------------------------------------------------------------------------
// File:         q9sig.S
//
// Description:  Test module "q9sig" (user state): installs a signal intercept routine and sleeps
//               until a signal arrives. The routine reports the signal and returns with Q$RTE; the
//               main line then exits with status 7.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_svcnum.h"
#include "modmac.inc"

    Q9X_MODHDR 1, 1, 0x80, 0, 1, 0, 4096

mod_name:
    .asciz "q9sig"
msg_ready:
    .ascii "q9sig: ready\n"
    .equ MSG_READY_LEN, . - msg_ready
msg_signal:
    .ascii "q9sig: signal 3 intercepted\n"
    .equ MSG_SIGNAL_LEN, . - msg_signal
msg_woke:
    .ascii "q9sig: woke\n"
    .equ MSG_WOKE_LEN, . - msg_woke
msg_bad:
    .ascii "q9sig: ERROR wrong signal\n"
    .equ MSG_BAD_LEN, . - msg_bad

    .balign 4
//-------------------------------------------------------------------------------------------------
// Function:     mod_entry
// Description:  Process entry (position independent, ESI = run address of "base").
// Parameter:    EAX                              process parameter
//               EBX                              static data base
// Return:       EAX - exit status 7 after the sleep was ended by a signal
//-------------------------------------------------------------------------------------------------
mod_entry:
    call base
base:
    popl %esi
    leal (intercept - base)(%esi), %edi
    Q9X_SVC Q9_SVC_ICPT, %edi, $0x51395139, $0, $0
    Q9X_PRINT msg_ready, MSG_READY_LEN
    Q9X_SVC Q9_SVC_SLEEP, $0, $0, $0, $0 /* sleep until signalled */
    Q9X_PRINT msg_woke, MSG_WOKE_LEN
    Q9X_EXIT $7

//-------------------------------------------------------------------------------------------------
// Function:     intercept
// Description:  Signal intercept routine; runs on the process stack below the interrupted context
//               and must end with Q$RTE.
// Parameter:    EAX                              signal code
//               EBX                              intercept data value given to Q$Icpt
// Return:       Never (Q$RTE resumes the interrupted context).
//-------------------------------------------------------------------------------------------------
intercept:
    call ibase
ibase:
    popl %esi
    addl $(base - ibase), %esi          /* ESI = run address of "base" */
    cmpl $3, %eax
    jne bad_signal
    cmpl $0x51395139, %ebx
    jne bad_signal
    Q9X_PRINT msg_signal, MSG_SIGNAL_LEN
    Q9X_SVC Q9_SVC_RTE, $0, $0, $0, $0
bad_signal:
    Q9X_PRINT msg_bad, MSG_BAD_LEN
    Q9X_SVC Q9_SVC_RTE, $0, $0, $0, $0

mod_end:
