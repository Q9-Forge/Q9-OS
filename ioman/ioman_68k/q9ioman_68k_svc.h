//-------------------------------------------------------------------------------------------------
// File:         q9ioman_68k_svc.h
//
// Description:  Q$IOQu, Q$IODel and Q$PErr of the 68k I/O manager (q9ioman_68k_svc.c).
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-26| 0.10| Initial version                                                          | cla
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9IOMAN_68K_SVC_H
#define Q9IOMAN_68K_SVC_H

#include "q9ioman_68k_pathdesc.h"

#define Q9_SVC_PERR    0x0FU    // Q$PErr
#define Q9_SVC_IOQU    0x2BU    // Q$IOQu
#define Q9_SVC_IODEL   0x33U    // Q$IODel
#define Q9_ERR_MODBSY  0xD1U    // module busy

Q9IOMAN_Status q9ioman_68k_ioqu(Q9IOMAN_u16 owner, Q9IOMAN_u16 self, Q9IOMAN_u16 *error);
void q9ioman_68k_ioq_wake(Q9IOMAN_u16 owner);
Q9IOMAN_Status q9ioman_68k_iodel(Q9IOMAN_DevPathTable *table, Q9IOMAN_Addr module,
                                 Q9IOMAN_u16 *error);
void q9ioman_68k_perr(Q9IOMAN_DevPathTable *table, Q9IOMAN_u16 message_path, Q9IOMAN_u16 code,
                      const Q9IOMAN_Caller *caller);

#endif
