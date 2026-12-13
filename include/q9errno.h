//-------------------------------------------------------------------------------------------------
// File:         q9errno.h
//
// Description:  Universal Q9-OS error codes shared by every kernel port.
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

#ifndef Q9_ERRNO_H
#define Q9_ERRNO_H

/*
 * The numbers follow the Q9 error numbering (group 0); existing
 * programs depend on them, so they must not change.
 */
#define Q9_ERR_OK      0x00   /* no error */
#define Q9_ERR_BADVEC  0x85   /* Q$Strap: exception vector out of range */
#define Q9_ERR_PERMIT  0xA4   /* caller is not the superuser */
#define Q9_ERR_DIFFER  0xA5   /* Q$Cmpnam: names differ */
#define Q9_ERR_EVNTID  0xA7   /* invalid event ID */
#define Q9_ERR_EVNF    0xA8   /* event not found */
#define Q9_ERR_EVBUSY  0xA9   /* event in use (create, delete) */
#define Q9_ERR_EVPARM  0xAA   /* impossible event parameters */
#define Q9_ERR_NOTME   0xB0   /* interrupt routine: not my interrupt */
#define Q9_ERR_SLOT    0xB3   /* library slot invalid or in use */
#define Q9_ERR_USRST   0xB5   /* usemaphore needs a reset (owner ended) */
#define Q9_ERR_USNORST 0xB6   /* EV_RESET on a usemaphore without need */
#define Q9_ERR_EAGAIN  0x70001 /* non-blocking operation would block */
#define Q9_ERR_TSTATE  0xB0001 /* thread state does not allow it (detach
                                  twice, chain with threads) */
#define Q9_ERR_WAITSIG 0xB1  /* wait for one child ended by a signal
                                 (service 93; also preset by Q$Sema) */
#define Q9_ERR_LOCKID  0xC6  /* invalid lock ID */
#define Q9_ERR_NOLOCK  0xC7   /* lock not obtained */
#define Q9_ERR_PTHFUL  0xC8   /* path table full */
#define Q9_ERR_BPNUM   0xC9   /* bad path number */
#define Q9_ERR_BMODE   0xCB   /* bad I/O mode */
#define Q9_ERR_DEVOVF  0xCC   /* device table full */
#define Q9_ERR_DIR     0xD6   /* directory error */
#define Q9_ERR_BPNAM   0xD7   /* bad path name */
#define Q9_ERR_NOTRDY  0xF6   /* device not ready */
#define Q9_ERR_FULL    0xF8   /* device full */
#define Q9_ERR_DEVBSY  0xFA   /* device busy */
#define Q9_ERR_EOF     0xD3   /* end of file */
#define Q9_ERR_VCTBSY  0xD4   /* interrupt vector already in use */
#define Q9_ERR_BMID    0xCD   /* bad module ID (sync word) */
#define Q9_ERR_DIRFUL  0xCE   /* module directory full */
#define Q9_ERR_MEMFUL  0xCF   /* memory full */
#define Q9_ERR_UNKSVC  0xD0   /* unknown service request */
#define Q9_ERR_MODBSY  0xD1   /* module busy (still linked) */
#define Q9_ERR_BPADDR  0xD2   /* bad address / boundary error */
#define Q9_ERR_PNNF    0xD8   /* path name not found */
#define Q9_ERR_CEF     0xDA   /* file exists already */
#define Q9_ERR_MNF     0xDD   /* module not found */
#define Q9_ERR_NOCLK   0xDE   /* no clock running (Q$Alarm) */
#define Q9_ERR_IPRCID  0xE0   /* illegal process ID */
#define Q9_ERR_PARAM   0xE1   /* bad parameter */
#define Q9_ERR_NOCHLD  0xE2   /* process has no children */
#define Q9_ERR_ITRAP   0xE3   /* illegal trap number, slot in use, or not
                                 a trap handler module */
#define Q9_ERR_PRCABT  0xE4  /* process aborted (kill signal) */
#define Q9_ERR_PRCFUL  0xE5   /* process table full */
#define Q9_ERR_KWNMOD  0xE7   /* module already known */
#define Q9_ERR_BMCRC   0xE8   /* bad module CRC */
#define Q9_ERR_USIGP   0xE9  /* signal queue of the receiver is full;
                                 also: a wait ended by a signal */
#define Q9_ERR_DELSP   0xDF   /* deleting stack memory (Q$Mem) */
#define Q9_ERR_DNE     0xEE   /* directory not empty (Q$Delmdir) */
#define Q9_ERR_NEMOD   0xEA  /* not an executable program module */
#define Q9_ERR_BNAM   0xEB   /* bad name */
#define Q9_ERR_BMHP    0xEC   /* bad module header parity */
#define Q9_ERR_NORAM   0xED   /* no RAM available */
#define Q9_ERR_DEADLK  0xFE   /* lock wait would deadlock */

#endif /* Q9_ERRNO_H */
