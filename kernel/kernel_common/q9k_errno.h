/*-------------------------------------------------------------------------------------------------
 * File:         q9k_errno.h
 *
 * Description:  Shared Q9-System kernel error codes (group 0 and extended codes). Existing
 *               programs and utilities depend on these exact numeric values, so they must not
 *               change.
 *
 *               Architecture note: core module, memory and process error codes (OK, PERMIT,
 *               DIFFER, BMID, MEMFUL, UNKSVC, BPADDR, MNF, IPRCID, NOCHLD, PRCABT, PRCFUL,
 *               BMCRC, BNAM, BMHP, NORAM) are identical across 68k, x86 and ARM64. Event error
 *               codes below (0xA7..0xAA) match the x86/ARM64 interface; kernel_68k/q9m68k_event.c
 *               retains its 68k event numbering (0xBD..0xBF, 0xF8) separately.
 * Owner:        afoe / gud
 * Version:      0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version                                                          | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

#ifndef Q9K_ERRNO_H
#define Q9K_ERRNO_H

#define Q9K_ERR_OK      0x00U    /* no error */
#define Q9K_ERR_BADVEC  0x85U    /* Q$Strap: exception vector out of range */
#define Q9K_ERR_PERMIT  0xA4U    /* caller is not the superuser */
#define Q9K_ERR_DIFFER  0xA5U    /* Q$Cmpnam: names differ */
#define Q9K_ERR_EVNTID  0xA7U    /* invalid event ID (x86/ARM64; 68k uses 0xBD) */
#define Q9K_ERR_EVNF    0xA8U    /* event not found (x86/ARM64; 68k uses 0xBE) */
#define Q9K_ERR_EVBUSY  0xA9U    /* event in use (x86/ARM64; 68k uses 0xBF) */
#define Q9K_ERR_EVPARM  0xAAU    /* impossible event parameters */
#define Q9K_ERR_NOTME   0xB0U    /* interrupt routine: not my interrupt */
#define Q9K_ERR_WAITSIG 0xB1U    /* wait for one child ended by a signal */
#define Q9K_ERR_SLOT    0xB3U    /* library slot invalid or in use */
#define Q9K_ERR_USRST   0xB5U    /* usemaphore needs a reset (owner ended) */
#define Q9K_ERR_USNORST 0xB6U    /* EV_RESET on a usemaphore without need */
#define Q9K_ERR_LOCKID  0xC6U    /* invalid lock ID */
#define Q9K_ERR_NOLOCK  0xC7U    /* lock not obtained */
#define Q9K_ERR_BMID    0xCDU    /* bad module ID (sync word) */
#define Q9K_ERR_DIRFUL  0xCEU    /* module directory full */
#define Q9K_ERR_MEMFUL  0xCFU    /* memory full */
#define Q9K_ERR_UNKSVC  0xD0U    /* unknown service request */
#define Q9K_ERR_MODBSY  0xD1U    /* module busy (still linked) */
#define Q9K_ERR_BPADDR  0xD2U    /* bad address / boundary error */
#define Q9K_ERR_VCTBSY  0xD4U    /* interrupt vector already in use */
#define Q9K_ERR_MNF     0xDDU    /* module not found */
#define Q9K_ERR_NOCLK   0xDEU    /* no clock running (Q$Alarm) */
#define Q9K_ERR_DELSP   0xDFU    /* deleting stack memory (Q$Mem) */
#define Q9K_ERR_IPRCID  0xE0U    /* illegal process ID */
#define Q9K_ERR_PARAM   0xE1U    /* bad parameter */
#define Q9K_ERR_NOCHLD  0xE2U    /* process has no children */
#define Q9K_ERR_ITRAP   0xE3U    /* illegal trap number, slot in use, or not a trap handler */
#define Q9K_ERR_PRCABT  0xE4U    /* process aborted (kill signal) */
#define Q9K_ERR_PRCFUL  0xE5U    /* process table full */
#define Q9K_ERR_KWNMOD  0xE7U    /* module already known */
#define Q9K_ERR_BMCRC   0xE8U    /* bad module CRC */
#define Q9K_ERR_USIGP   0xE9U    /* signal queue full; also wait ended by a signal */
#define Q9K_ERR_NEMOD   0xEAU    /* not an executable program module */
#define Q9K_ERR_BNAM    0xEBU    /* bad name */
#define Q9K_ERR_BMHP    0xECU    /* bad module header parity */
#define Q9K_ERR_NORAM   0xEDU    /* no RAM available */
#define Q9K_ERR_DNE     0xEEU    /* directory not empty (Q$Delmdir) */
#define Q9K_ERR_DEADLK  0xFEU    /* lock wait would deadlock */

/* Extended group error codes (32-bit). */
#define Q9K_ERR_EAGAIN  0x70001U /* non-blocking operation would block */
#define Q9K_ERR_TSTATE  0xB0001U /* thread state does not allow operation */

#endif /* Q9K_ERRNO_H */
