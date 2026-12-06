//-------------------------------------------------------------------------------------------------
// File:         q9x86_errno.h
//
// Description:  Kernel error codes of the Q9-OS x86 kernel (compatibility facade forwarding to
//               kernel_common/q9k_errno.h).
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
// 26-12-06| 0.11| Forward Q9_ERR_* constants to kernel_common/q9k_errno.h                  | gud
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9X86_ERRNO_H
#define Q9X86_ERRNO_H

#include "../kernel_common/q9k_errno.h"

#define Q9_ERR_OK      Q9K_ERR_OK
#define Q9_ERR_BADVEC  Q9K_ERR_BADVEC
#define Q9_ERR_PERMIT  Q9K_ERR_PERMIT
#define Q9_ERR_DIFFER  Q9K_ERR_DIFFER
#define Q9_ERR_EVNTID  Q9K_ERR_EVNTID
#define Q9_ERR_EVNF    Q9K_ERR_EVNF
#define Q9_ERR_EVBUSY  Q9K_ERR_EVBUSY
#define Q9_ERR_EVPARM  Q9K_ERR_EVPARM
#define Q9_ERR_NOTME   Q9K_ERR_NOTME
#define Q9_ERR_SLOT    Q9K_ERR_SLOT
#define Q9_ERR_USRST   Q9K_ERR_USRST
#define Q9_ERR_USNORST Q9K_ERR_USNORST
#define Q9_ERR_EAGAIN  Q9K_ERR_EAGAIN
#define Q9_ERR_TSTATE  Q9K_ERR_TSTATE
#define Q9_ERR_WAITSIG Q9K_ERR_WAITSIG
#define Q9_ERR_LOCKID  Q9K_ERR_LOCKID
#define Q9_ERR_NOLOCK  Q9K_ERR_NOLOCK
#define Q9_ERR_VCTBSY  Q9K_ERR_VCTBSY
#define Q9_ERR_BMID    Q9K_ERR_BMID
#define Q9_ERR_DIRFUL  Q9K_ERR_DIRFUL
#define Q9_ERR_MEMFUL  Q9K_ERR_MEMFUL
#define Q9_ERR_UNKSVC  Q9K_ERR_UNKSVC
#define Q9_ERR_MODBSY  Q9K_ERR_MODBSY
#define Q9_ERR_BPADDR  Q9K_ERR_BPADDR
#define Q9_ERR_MNF     Q9K_ERR_MNF
#define Q9_ERR_NOCLK   Q9K_ERR_NOCLK
#define Q9_ERR_IPRCID  Q9K_ERR_IPRCID
#define Q9_ERR_PARAM   Q9K_ERR_PARAM
#define Q9_ERR_NOCHLD  Q9K_ERR_NOCHLD
#define Q9_ERR_ITRAP   Q9K_ERR_ITRAP
#define Q9_ERR_PRCABT  Q9K_ERR_PRCABT
#define Q9_ERR_PRCFUL  Q9K_ERR_PRCFUL
#define Q9_ERR_KWNMOD  Q9K_ERR_KWNMOD
#define Q9_ERR_BMCRC   Q9K_ERR_BMCRC
#define Q9_ERR_USIGP   Q9K_ERR_USIGP
#define Q9_ERR_DELSP   Q9K_ERR_DELSP
#define Q9_ERR_DNE     Q9K_ERR_DNE
#define Q9_ERR_NEMOD   Q9K_ERR_NEMOD
#define Q9_ERR_BNAM    Q9K_ERR_BNAM
#define Q9_ERR_BMHP    Q9K_ERR_BMHP
#define Q9_ERR_NORAM   Q9K_ERR_NORAM
#define Q9_ERR_DEADLK  Q9K_ERR_DEADLK

#endif /* Q9X86_ERRNO_H */
