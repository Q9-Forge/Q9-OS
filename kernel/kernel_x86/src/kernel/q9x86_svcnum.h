/*
 * File:        q9x86_svcnum.h
 * Description: System call numbers and parameter block layouts of the
 *              INT 0xFF gate. Plain #defines only: included from C and
 *              from assembler sources.
 * Owner:       afoe
 * Version:     0.3.0
 * Date:        2026-11-15
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-14  fbl   Initial version.
 *   2    2026-11-14  fbl   Q$Wait, Q$Send, Q$Icpt, Q$RTE.
 *   3    2026-11-15  fbl   Q9 compatibility: real function codes,
 *                          real block header (error at 4, parameter size
 *                          at 8, parameters from 12) and per-service
 *                          parameter offsets.
 *   4    2026-11-15  fbl   Fork parameter record (Q9X_FP_*).
 *   5    2026-11-15  fbl   Q$Ssvc block; the size field counts the whole
 *                          block.
 *   6    2026-11-15  fbl   Q$Findpd, Q$Chkmem, Q$Iofork, Q$Ioexit.
 *   7    2026-11-15  fbl   Q$Cpymem, Q$Initdata, Q$Move, Q$Getsys,
 *                          Q$Setsys, Q$Irq.
 *   8    2026-11-15  fbl   Blocks are packed to 2 bytes (Q$Chkmem fixed);
 *                          Q$Event, Q$Time, Q$Stime, service 24, locks.
 *   9    2026-11-15  fbl   Q$Forkm, Q$Cctl, Q$Gblkmp, Q$Gprdsc, Q$Gprdbt,
 *                          Q$Modaddr, Q$Unload, Q$Suser, Q$Sysid.
 *   10   2026-11-15  fbl   Q$Gmoddr, Q$Getmdp; the block pointer is in EAX;
 *                          Q$Load; Q$Alarm, Q$Chain; Q$Crc, Q$Strap,
 *                          Q$Sigmask, Q$Datmod.
 *   11   2026-11-16  fbl   Q$Setcrc, Q$Sema, Q$Vmodul, Q$Sprior.
 *   12   2026-11-17  fbl   Q$Tlink, Q$Tlinkm, trap vector, Q$Permit,
 *                          Q$Protect, Q$Aproc, service 93 (wait for one
 *                          child).
 *   13   2026-11-17  fbl   Q$Chainm (block as Q$Chain, module header at
 *                          the name field), Q$Mem (block as Q$Srqmem);
 *                          event operations TRYWAIT, RESET, flag Q$Usema.
 *   14   2026-11-17  fbl   Module directory services Q$Mkmdir, Q$Chmdir,
 *                          Q$Delmdir, Q$Cmdperm, Q$Altmdir; thread
 *                          services 25, 30, 42.
 *   15   2026-11-17  fbl   Service 93 operations 1/2; Q$Allprc, Q$Retpd.
 *   16   2026-11-24  fbl   Q$Clrsigs, Q$Sigrs, Q$Sspd, Q$Nproc, Q$Sysdbg,
 *                          Q$Linkm, Q$Slinkm, Q$Fmod; debugger services
 *                          Q$Dfork, Q$Dforkm, Q$Dexec, Q$Dexit, Q$Dattach.
 */

#ifndef Q9X86_SVCNUM_H
#define Q9X86_SVCNUM_H

/*
 * Calling convention (as on Q9/x86): EAX points to a parameter
 * block, INT 0xFF enters the kernel, the error code is returned in the
 * block. Programs also load ECX with the block to read the result;
 * system modules (RBF) set only EAX. Function codes and field offsets below are the ones the
 * Q9 interface uses; the names are our own.
 */
#define Q9X_SVC_VECTOR    0xFF      /* software interrupt vector */

/* Common block header. */
#define Q9X_PB_CODE       0         /* u16 function code */
#define Q9X_PB_EDITION    2         /* u16 edition of the call interface */
#define Q9X_PB_ERROR      4         /* u32 error code, set by the kernel */
#define Q9X_PB_PARAMSIZE  8         /* u32 size of the whole block */
#define Q9X_PB_PARAMS     12        /* first parameter */
#define Q9X_PB_P0         12        /* parameter slots as 32-bit words */
#define Q9X_PB_P1         16
#define Q9X_PB_P2         20
#define Q9X_PB_P3         24
#define Q9X_PB_MAXSIZE    40        /* largest block used so far (fork) */

#define Q9X_SVC_EDITION   1         /* edition all current services use */

/* Function codes (decimal), fixed by the Q9 interface. */
#define Q9_SVC_ALARM       1         /* alarms: signal or routine */
#define Q9_SVC_CLRSIGS     7         /* clear the signal queue of a process */
#define Q9_SVC_FMOD        19        /* find a module directory node (system) */
#define Q9_SVC_NPROC       38        /* start the next process (system) */
#define Q9_SVC_SSPD        59        /* suspend a process */
#define Q9_SVC_SYSDBG      60        /* call the system debugger */
#define Q9_SVC_LINKM       77        /* link a module given by its address */
#define Q9_SVC_SLINKM      78        /* link a library given by its address */
#define Q9_SVC_SIGRS       84        /* resize the signal queue */
#define Q9_SVC_DEXEC       12        /* run a debugged child */
#define Q9_SVC_DEXIT       13        /* end a debugged child */
#define Q9_SVC_DFORK       15        /* fork a child under debugger control */
#define Q9_SVC_DFORKM      76        /* same with a linked module */
#define Q9_SVC_DATTACH     94        /* attach the debugger to a process */
#define Q9_SVC_ALLPRC      2         /* allocate a process descriptor
                                       (system state) */
#define Q9_SVC_RETPD       46        /* return it (system state) */
#define Q9_SVC_CCTL        5         /* cache control */
#define Q9_SVC_CHKMEM      6         /* check access to a memory range */
#define Q9_SVC_CMPNAM      8         /* compare a name with a pattern */
#define Q9_SVC_CPYMEM      9         /* copy memory of another process */
#define Q9_SVC_CRC         10        /* 24-bit module CRC */
#define Q9_SVC_DATMOD      11        /* create a data module */
#define Q9_SVC_SETCRC      49        /* header parity and CRC of a module */
#define Q9_SVC_APROC       4         /* make a process runnable */
#define Q9_SVC_PERMIT      43       /* allow access to memory (no-op
                                       without memory protection) */
#define Q9_SVC_PROTECT     44        /* withdraw that access (no-op) */
#define Q9_SVC_SPRIOR      51        /* set the priority of a process */
#define Q9_SVC_TLINK       62        /* link a trap handler by name */
#define Q9_SVC_TLINKM      79        /* link a trap handler by module address */
#define Q9_SVC_VMODUL      65       /* validate a module in memory and enter
                                       it in the directory (system state) */
#define Q9_SVC_WAITPID     93        /* wait for one given child (operation 0) */
#define Q9_SVC_SEMA        96        /* semaphore operation */
#define Q9_SVC_EVENT       16        /* events (operation in the block) */
#define Q9_SVC_EXIT        17
#define Q9_SVC_FINDPD      18        /* system state only */
#define Q9_SVC_GBLKMP      20        /* free memory block map */
#define Q9_SVC_GMODDR      21        /* copy the module directory */
#define Q9_SVC_GPRDSC      22        /* copy a process descriptor */
#define Q9_SVC_GPRDBT      23        /* copy the process table */
#define Q9_SVC_YIELD       24        /* our name: give up the CPU (I/O
                                       manager calls it at exit) */
#define Q9_SVC_THCREATE    25        /* create a thread */
#define Q9_SVC_THEXIT      30        /* end the calling thread */
#define Q9_SVC_THCTL       42        /* thread control */
#define Q9_SVC_ID          26
#define Q9_SVC_ICPT        27
#define Q9_SVC_INITDATA    28        /* initialize static storage of a module */
#define Q9_SVC_IRQ         29        /* system state only */
#define Q9_SVC_LINK        32
#define Q9_SVC_LOAD        33        /* load a module file */
#define Q9_SVC_MOVE        34        /* system state only: copy memory */
#define Q9_SVC_TIME        35        /* read the system time */
#define Q9_SVC_UNLINK      36
#define Q9_SVC_UNLOAD      37        /* unlink a module by name */
#define Q9_SVC_CHAIN       39        /* continue with another program */
#define Q9_SVC_CHAINM      75        /* same, program given by module address */
#define Q9_SVC_MEM         31        /* report or shrink the data area */
#define Q9_SVC_FORK        40
#define Q9_SVC_GETSYS      41        /* read a system global variable */
#define Q9_SVC_PRSNAM      45        /* parse a path name element */
#define Q9_SVC_RTE         47
#define Q9_SVC_SEND        48
#define Q9_SVC_STIME       50        /* set the system time (superuser) */
#define Q9_SVC_SUSER       52        /* set the user ID */
#define Q9_SVC_SIGMASK     53        /* mask/unmask signals */
#define Q9_SVC_SLEEP       54
#define Q9_SVC_SRQMEM      55
#define Q9_SVC_SRTMEM      56
#define Q9_SVC_SSVC        57        /* system state only */
#define Q9_SVC_STRAP       58        /* set exception routines */
#define Q9_SVC_SYSID       61        /* system identification */
#define Q9_SVC_WAIT        66
#define Q9_SVC_MKMDIR      67        /* create a module directory */
#define Q9_SVC_CHMDIR      68        /* change the current module directory */
#define Q9_SVC_DELMDIR     69        /* delete an empty module directory */
#define Q9_SVC_CMDPERM     70        /* change module directory permissions */
#define Q9_SVC_ALTMDIR     71        /* change the alternate module directory */
#define Q9_SVC_SLINK       72        /* link a subroutine library */
#define Q9_SVC_GETMDP      73        /* paths of the module directories */
#define Q9_SVC_FORKM       74        /* fork from a linked module */
#define Q9_SVC_MODADDR     80        /* module containing an address */
#define Q9_SVC_SETSYS      81        /* write a system global (superuser) */
#define Q9_IO_IOFORK     132       /* provided by IOMan, system state */
#define Q9_IO_IOEXIT      133       /* provided by IOMan, system state */
#define Q9_SVC_CRLK        134       /* kernel locks, system state only */
#define Q9_SVC_ACQLK       135
#define Q9_SVC_CAQLK       136
#define Q9_SVC_RELLK       137
#define Q9_SVC_DELLK       138
#define Q9_SVC_DDLK        139
#define Q9_SVC_WAITLK      143

/* Q9 private debug calls, above the regular codes (they end at 166). */
#define Q9_SVC_Q9_CONWRITE 0xF0      /* write text to the kernel console */
#define Q9_SVC_Q9_TICKS    0xF1      /* read the tick counter */

#define Q9X_SVC_COUNT     0x100     /* size of the dispatch tables */

/* ---- parameter offsets per service (from the block start) -------------- */

/* Q$Link */
#define Q9X_LINK_NAME     12        /* in:  u32 module name pointer */
#define Q9X_LINK_HEAD     16        /* out: u32 module address */
#define Q9X_LINK_EXEC     20        /* out: u32 execution entry */
#define Q9X_LINK_TYLAN    24        /* in/out: u16 type/language, 0 = any */
#define Q9X_LINK_ATTREV   26        /* out: u16 attributes/revision */

/* Q$Unlink */
#define Q9X_UNLINK_HEAD   12        /* in:  u32 module address */

/* Q$Fork */
#define Q9X_FORK_PRIORITY 12        /* in:  u16 priority, 0 = inherit */
#define Q9X_FORK_PATHS    14        /* in:  u16 paths to inherit (unused) */
#define Q9X_FORK_PROCID   16        /* out: u32 process ID of the child */
#define Q9X_FORK_NAME     20        /* in:  u32 module name pointer */
#define Q9X_FORK_PARAMS   24        /* in:  u32 parameter pointer */
#define Q9X_FORK_MEMSIZE  28        /* in:  u32 additional memory */
#define Q9X_FORK_PARSIZE  32        /* in:  u32 parameter size */
#define Q9X_FORK_TYLAN    36        /* in:  u16 type/language, 0 = any */
#define Q9X_FORK_ORPHAN   38        /* in:  u16 non-zero: no parent */

/* Q$Forkm: as Q$Fork with a module address instead of the name. */
#define Q9X_FORKM_HEAD    20        /* in:  u32 module address */
#define Q9X_FORKM_ORPHAN  36        /* in:  u16 non-zero: no parent */

/* Q$Wait */
#define Q9X_WAIT_CHILD    12        /* out: u32 child ID, 0 = signal */
#define Q9X_WAIT_STATUS   16        /* out: u32 exit status of the child */

/* Q$Exit */
#define Q9X_EXIT_STATUS   12        /* in:  u32 exit status */

/* Q$Send */
#define Q9X_SEND_PROCID   12        /* in:  u32 receiver */
#define Q9X_SEND_SIGNAL   16        /* in:  u32 signal code */

/* Q$Icpt */
#define Q9X_ICPT_FUNCTION 12        /* in:  u32 intercept routine */
#define Q9X_ICPT_DATA     16        /* in:  u32 data pointer for it */

/* Q$Rte */
#define Q9X_RTE_MODE      12        /* in:  u32 mode (unused) */

/* Q$Sleep */
#define Q9X_SLEEP_TICKS   12        /* in/out: u32 ticks; bit 31: 1/256 s */
#define Q9X_SLEEP_SIGNAL  16        /* out: u32 signal that ended the sleep */

/* Q$Id */
#define Q9X_ID_PROCID     12        /* out: u32 process ID */
#define Q9X_ID_PRIORITY   16        /* out: u16 priority */
#define Q9X_ID_AGE        18        /* out: u16 age */
#define Q9X_ID_SCHEDULE   20        /* out: u32 scheduling constant */
#define Q9X_ID_USER       24        /* out: u32 group.user */

/* Q$Findpd */
#define Q9X_FINDPD_ID     12        /* in:  u32 process ID */
#define Q9X_FINDPD_DESC   16        /* out: u32 process descriptor */

/* Q$Chkmem */
#define Q9X_CHKMEM_SIZE   12        /* in:  u32 size of the range */
#define Q9X_CHKMEM_MODE   16        /* in:  u16 access mode */
#define Q9X_CHKMEM_ADDR   18        /* in:  u32 start of the range */
#define Q9X_CHKMEM_PROC   22        /* in:  u32 process descriptor */
#define Q9X_CHKMEM_BLOCK  26        /* size of the block (as IOMan uses it) */

/*
 * Q$Event. The blocks of Q9/x86 are packed to 2 bytes: after the
 * u16 operation code the event ID follows at offset 14. Common fields:
 */
#define Q9X_EV_OP         12        /* in:  u16 operation (Q9X_EVOP_*) */
#define Q9X_EV_ID         14        /* in:  u32 event ID (link: out) */
#define Q9X_EV_VALUE      18        /* in/out: i32 value */
#define Q9X_EV_SIGNAL     22        /* out: u32 signal that ended a wait */
#define Q9X_EV_ACTV       22        /* in:  u32 set/signal: wake all */
#define Q9X_EV_MIN        26        /* in:  i32 wait: lower bound */
#define Q9X_EV_MAX        30        /* in:  i32 wait: upper bound */
#define Q9X_EV_MASK       26        /* in:  u32 bit waits: mask */
#define Q9X_EV_PATTERN    30        /* in:  u32 change wait: old pattern */
#define Q9X_EV_SMASK      22        /* in:  u32 setor/and/xor: mask */
#define Q9X_EV_SACTV      26        /* in:  u32 setor/and/xor: wake all */
#define Q9X_EV_LINK_NAME  18        /* in:  u32 link: name */
#define Q9X_EV_DEL_NAME   14        /* in:  u32 delete: name */
#define Q9X_EV_INFO_SIZE  18        /* in:  u32 info: buffer size */
#define Q9X_EV_INFO_BUF   22        /* in:  u32 info: buffer */
#define Q9X_EV_CR_WINC    14        /* create: i16 wait increment */
#define Q9X_EV_CR_SINC    16        /* create: i16 signal increment */
#define Q9X_EV_CR_PERM    18        /* create: u16 permissions */
#define Q9X_EV_CR_COLOR   20        /* create: u16 memory type */
#define Q9X_EV_CR_ID      22        /* create: out u32 event ID */
#define Q9X_EV_CR_NAME    26        /* create: u32 name */
#define Q9X_EV_CR_VALUE   30        /* create: i32 initial value */
#define Q9X_EV_BLOCK      34        /* largest event block */

/* Event operations (low bits of Q9X_EV_OP). */
#define Q9X_EVOP_LINK     0
#define Q9X_EVOP_UNLNK    1
#define Q9X_EVOP_CREAT    2
#define Q9X_EVOP_DELET    3
#define Q9X_EVOP_WAIT     4
#define Q9X_EVOP_WAITR    5
#define Q9X_EVOP_READ     6
#define Q9X_EVOP_INFO     7
#define Q9X_EVOP_SIGNL    8
#define Q9X_EVOP_PULSE    9
#define Q9X_EVOP_SET      10
#define Q9X_EVOP_SETR     11
#define Q9X_EVOP_ANYSET   12
#define Q9X_EVOP_ALLSET   13
#define Q9X_EVOP_ANYCLR   14
#define Q9X_EVOP_ALLCLR   15
#define Q9X_EVOP_TSTSET   16
#define Q9X_EVOP_CHANGE   17
#define Q9X_EVOP_SETOR    18
#define Q9X_EVOP_SETAND   19
#define Q9X_EVOP_SETXOR   20
#define Q9X_EVOP_TRYWAIT  21        /* wait without blocking (EAGAIN) */
#define Q9X_EVOP_RESET    22        /* usemaphore only: claim and reset */
#define Q9X_EVOP_SEMA     0x800     /* flag Q$Usema: usemaphore operation */

/* Q$Prsnam (packed: the delimiter is a byte, padding follows) */
#define Q9X_PRSNAM_NAME    12       /* in:  u32 path name */
#define Q9X_PRSNAM_LENGTH  16       /* out: u32 length of the element */
#define Q9X_PRSNAM_DELIM   20       /* out: u8 character after it */
#define Q9X_PRSNAM_UPDATED 22       /* out: u32 start of the element */
#define Q9X_PRSNAM_SIZE    26

/* Q$Cmpnam */
#define Q9X_CMPNAM_LENGTH  12       /* in:  u32 characters of the pattern */
#define Q9X_CMPNAM_STRING  16       /* in:  u32 name (NUL-terminated) */
#define Q9X_CMPNAM_PATTERN 20       /* in:  u32 pattern with '*', '?' */
#define Q9X_CMPNAM_RESULT  24       /* out: i32 difference */

/* Q$Slink (packed) */
#define Q9X_SLINK_NUMBER   12       /* in:  u16 library slot 0..15 */
#define Q9X_SLINK_NAME     14       /* in:  u32 module name, empty = free */
#define Q9X_SLINK_EXEC     18       /* out: u32 execution entry */
#define Q9X_SLINK_DATA     22       /* out: u32 data pointer (with bias) */
#define Q9X_SLINK_HEAD     26       /* out: u32 module header */
#define Q9X_SLINK_SIZE     30

/* Q$Time / Q$Stime */
#define Q9X_TIME_SECONDS  12        /* time in seconds */
#define Q9X_TIME_TICKS    16        /* Q$Time out: rate << 16 | tick in second */

/* Kernel locks (system state) */
#define Q9X_LK_ID         12        /* lock ID (Q$Crlk: out) */
#define Q9X_LK_SIGNAL     16        /* Q$Acqlk/Q$Waitlk out: signal */
#define Q9X_LK_PROCID     12        /* Q$Ddlk in: process the caller waits for */

/* Q$Iofork / Q$Ioexit */
#define Q9X_IOFORK_PARENT 12        /* in:  u32 parent process ID */
#define Q9X_IOFORK_CHILD  16        /* in:  u32 new process ID */
#define Q9X_IOFORK_PATHS  20        /* in:  u32 number of paths to inherit */
#define Q9X_IOFORK_SIZE   24
#define Q9X_IOEXIT_PROCID 12        /* in:  u32 process ID */
#define Q9X_IOEXIT_PATHS  16        /* in:  u32 first path to close; bit 31:
                                       keep the I/O data record */
#define Q9X_IOEXIT_SIZE   20

/* Q$Ssvc (the fields after the flags are not aligned) */
#define Q9X_SSVC_COUNT    12        /* in:  u32 number of service records */
#define Q9X_SSVC_FLAGS    16        /* in:  u16 1 = user table, 2 = system */
#define Q9X_SSVC_TABLE    18        /* in:  u32 address of the records */
#define Q9X_SSVC_DATA     22        /* in:  u32 data pointer for the routines */
#define Q9X_SSVC_SIZE     26        /* size of the block */

/* Q$Move (system state) */
#define Q9X_MOVE_FROM     12        /* in:  u32 source */
#define Q9X_MOVE_TO       16        /* in:  u32 destination */
#define Q9X_MOVE_COUNT    20        /* in:  u32 number of bytes */

/* Q$Cctl: block size 0x18 from user state, 0x20 from system state */
#define Q9X_CCTL_CONTROL  12        /* in:  u32 control flags */
#define Q9X_CCTL_ADDR     16        /* in:  u32 start (user state) */
#define Q9X_CCTL_SIZE     20        /* in:  u32 size (user state) */
#define Q9X_CCTL_USER_BLOCK   0x18
#define Q9X_CCTL_SYS_BLOCK    0x20
#define Q9X_CCTL_GET_ROUTINE  0x8000U /* system: return routine and globals */
#define Q9X_CCTL_ROUTINE  16        /* out: u32 flush routine (system) */
#define Q9X_CCTL_GLOBALS  20        /* out: u32 its globals (system) */
#define Q9X_CCTL_SYS_ADDR 24        /* in:  u32 start (system) */
#define Q9X_CCTL_SYS_SIZE 28        /* in:  u32 size (system) */

/* Q$Gblkmp */
#define Q9X_GBLKMP_START  12        /* in:  u32 lowest block address */
#define Q9X_GBLKMP_BUFFER 16        /* in:  u32 buffer for (address, size) */
#define Q9X_GBLKMP_SIZE   20        /* in:  u32 buffer size in bytes */
#define Q9X_GBLKMP_MIN    24        /* out: u32 allocation granule */
#define Q9X_GBLKMP_SEGS   28        /* out: u32 number of free blocks */
#define Q9X_GBLKMP_TOTAL  32        /* out: u32 total memory */
#define Q9X_GBLKMP_FREE   36        /* out: u32 free memory */

/* Q$Gprdsc */
#define Q9X_GPRDSC_PROCID 12        /* in:  u32 process ID */
#define Q9X_GPRDSC_BUFFER 16        /* in:  u32 buffer */
#define Q9X_GPRDSC_COUNT  20        /* in/out: u32 bytes */
#define Q9X_GPRDSC_TYPE   24        /* in:  u32 1 = descriptor, 2 = data
                                       (edition 2 and later) */

/* Q$Sigmask */
#define Q9X_SIGMASK_MODE  12        /* in:  u32 0 clear, 1 raise, -1 lower */

/* Q$Strap */
#define Q9X_STRAP_STACK   12        /* in:  u32 exception stack */
#define Q9X_STRAP_TABLE   16        /* in:  u32 (vector, routine) pairs, -1 ends */

/* Q$Datmod (packed; 34 bytes, edition 2: 38 with the memory type) */
#define Q9X_DATMOD_NAME   12        /* in:  u32 module name */
#define Q9X_DATMOD_SIZE   16        /* in:  u32 size of the data area */
#define Q9X_DATMOD_ATTREV 20        /* in:  u16 attributes/revision */
#define Q9X_DATMOD_TYLAN  22        /* out: u16 type/language */
#define Q9X_DATMOD_PERM   24        /* in:  u16 access permissions */
#define Q9X_DATMOD_EXEC   26        /* out: u32 data area */
#define Q9X_DATMOD_HEAD   30        /* out: u32 module header */
#define Q9X_DATMOD_COLOR  34        /* in:  u32 memory type (edition 2) */

/* Q$Setcrc (16 bytes) */
#define Q9X_SETCRC_HEAD   12        /* in:  u32 module header */

/* Service 93 (28 bytes): child ID and status out as with Q$Wait. */
#define Q9X_WAITPID_CHILD   12      /* in:  u32 child ID; out: ID (0 = none) */
#define Q9X_WAITPID_SIGNAL  20      /* op 0 out: u32 signal that ended the
                                       wait; op 1 in: signal sent to the
                                       caller when the child ends */
#define Q9X_WAITPID_OP      24      /* in:  u32 operation: 0 = wait, 1 = end
                                       signal, 2 = withdraw it */

/* Q$Allprc, Q$Retpd (system state) */
#define Q9X_ALLPRC_ID       12      /* out (Q$Retpd: in): u32 process ID */
#define Q9X_ALLPRC_DESC     16      /* out: u32 process descriptor */

/* Q$Aproc (16 bytes) */
#define Q9X_APROC_ID        12      /* in:  u32 process ID */

/* Q$Sspd, Q$Clrsigs (16 bytes) */
#define Q9X_PROCID_ID       12      /* in:  u32 process ID */

/* Q$Sigrs (16 bytes) */
#define Q9X_SIGRS_SIGNALS   12      /* in:  u32 new size of the signal queue */

/* Q$Sysdbg (20 bytes) */
#define Q9X_SYSDBG_PARAM1   12      /* in:  u32 for the debugger */
#define Q9X_SYSDBG_PARAM2   16      /* in:  u32 for the debugger */

/* Q$Linkm (24 bytes): as Q$Link with the module header in place of the
 * name. */
#define Q9X_LINKM_HEAD      12      /* in:  u32 module header */
#define Q9X_LINKM_EXEC      16      /* out: u32 execution entry */
#define Q9X_LINKM_TYLAN     20      /* in/out: u16 type/language, 0 = any */
#define Q9X_LINKM_ATTREV    22      /* out: u16 attributes/revision */

/* Q$Slinkm (26 bytes, packed like Q$Slink) */
#define Q9X_SLINKM_NUMBER   12      /* in:  u16 library slot 0..15 */
#define Q9X_SLINKM_HEAD     14      /* in:  u32 module header */
#define Q9X_SLINKM_EXEC     18      /* out: u32 execution entry */
#define Q9X_SLINKM_DATA     22      /* out: u32 data pointer (with bias) */

/* Q$Dfork (48 bytes) and Q$Dforkm (44 bytes) */
#define Q9X_DFORK_PRIORITY  12      /* in:  u16 priority, 0 = inherit */
#define Q9X_DFORK_PATHS     14      /* in:  u16 paths to inherit */
#define Q9X_DFORK_PROCID    16      /* out: u32 child ID */
#define Q9X_DFORK_REGS      20      /* in:  u32 register buffer (0x40 bytes,
                                       layout of the register frame) */
#define Q9X_DFORK_FREGS     24      /* in:  u32 floating point buffer */
#define Q9X_DFORK_NAME      28      /* in:  u32 name (Q$Dforkm: module) */
#define Q9X_DFORK_PARAMS    32      /* in:  u32 parameters */
#define Q9X_DFORK_MEMSIZE   36      /* in:  u32 additional memory */
#define Q9X_DFORK_PARSIZE   40      /* in:  u32 parameter size */
#define Q9X_DFORK_TYLAN     44      /* in:  u16 type/language (Q$Dfork) */

/* Q$Dexec (56 bytes, packed after the breakpoint count) */
#define Q9X_DEXEC_ID        12      /* in:  u32 child ID */
#define Q9X_DEXEC_MODE      16      /* in:  u32 mode (Q9X_DBG_M_*) */
#define Q9X_DEXEC_PARAMS    20      /* in:  u32 not used */
#define Q9X_DEXEC_NUM       24      /* in/out: u32 instructions to execute,
                                       0 = no limit; out: the rest */
#define Q9X_DEXEC_TOTAL     28      /* in/out: u32 instructions traced */
#define Q9X_DEXEC_EXCEPT    32      /* out: u32 exception or signal */
#define Q9X_DEXEC_ADDR      36      /* out: u32 address of the exception */
#define Q9X_DEXEC_NBPTS     40      /* in:  u16 number of breakpoints */
#define Q9X_DEXEC_BPTS      42      /* in:  u32 list of breakpoint addresses */
#define Q9X_DEXEC_STATUS    46      /* out: u32 reason (Q9X_DBG_S_*) */
#define Q9X_DEXEC_EXIT      50      /* out: u32 exit status of the child */
#define Q9X_DEXEC_SIZE      54
#define Q9X_DBG_M_INACTV    0U      /* no tracing */
#define Q9X_DBG_M_HARD      1U      /* breakpoints in the code, full speed */
#define Q9X_DBG_M_SOFT      2U      /* trace, breakpoint list */
#define Q9X_DBG_M_COUNT     3U      /* trace a number of instructions */
#define Q9X_DBG_S_FINISH    0U
#define Q9X_DBG_S_BRKPNT    1U
#define Q9X_DBG_S_EXCEPT    2U
#define Q9X_DBG_S_CHILDSIG  3U
#define Q9X_DBG_S_PARENTSIG 4U
#define Q9X_DBG_S_CHAIN     5U
#define Q9X_DBG_S_EXIT      6U
#define Q9X_DBG_S_FORK      9U

/* Q$Dexit (16 bytes): Q9X_PROCID_ID. Q$Dattach (24 bytes): */
#define Q9X_DATTACH_ID      12      /* in:  u32 process ID */
#define Q9X_DATTACH_REGS    16      /* in:  u32 register buffer */
#define Q9X_DATTACH_FREGS   20      /* in:  u32 floating point buffer */

/* Q$Fmod (22 bytes, packed) */
#define Q9X_FMOD_TYLAN      12      /* in:  u16 type/language, 0 = any */
#define Q9X_FMOD_ENTRY      14      /* out: u32 module directory node */
#define Q9X_FMOD_NAME       18      /* in:  u32 module name or path */

/* Q$Sprior (18 bytes) */
#define Q9X_SPRIOR_ID       12      /* in:  u32 process ID */
#define Q9X_SPRIOR_PRIORITY 16      /* in:  u16 new priority */

/* Trap calls: INT Q9X_TRAP_VECTOR, then u16 trap number (0..15) and u16
 * function number; execution continues behind these two words. */
#define Q9X_TRAP_VECTOR   0xFE

/* Q$Tlink (packed, 34 bytes) */
#define Q9X_TLINK_TRAP    12        /* in:  u16 trap number 0..15 */
#define Q9X_TLINK_NAME    14        /* in:  u32 module name, empty = unlink */
#define Q9X_TLINK_EXEC    18        /* out: u32 execution entry of the handler */
#define Q9X_TLINK_HEAD    22        /* out: u32 module header */
#define Q9X_TLINK_PARAMS  26        /* in:  u32 parameters (not used here) */
#define Q9X_TLINK_MEMSIZE 30        /* in:  u32 additional memory */

/* Q$Tlinkm (packed, 30 bytes) */
#define Q9X_TLINKM_TRAP    12       /* in:  u16 trap number 0..15 */
#define Q9X_TLINKM_HEAD    14       /* in:  u32 module header, 0 = unlink */
#define Q9X_TLINKM_EXEC    18       /* out: u32 execution entry */
#define Q9X_TLINKM_PARAMS  22       /* in:  u32 parameters (not used here) */
#define Q9X_TLINKM_MEMSIZE 26       /* in:  u32 additional memory */

/* Q$Vmodul (24 bytes) */
#define Q9X_VMODUL_HEAD   12        /* in:  u32 module header */
#define Q9X_VMODUL_BLOCK  16        /* in:  u32 memory block holding it */
#define Q9X_VMODUL_SIZE   20        /* in:  u32 size of that block */

/* Q$Sema (20 bytes) */
#define Q9X_SEMA_ADDR     12        /* in:  u32 semaphore record */
#define Q9X_SEMA_OP       16        /* in:  u32 1 P, 2 V, 3 init, 4 try */

/* Q$Crc */
#define Q9X_CRC_START     12        /* in:  u32 start of the range */
#define Q9X_CRC_COUNT     16        /* in:  u32 number of bytes */
#define Q9X_CRC_ACCUM     20        /* in/out: u32 CRC accumulator */

/* Q$Chain */
#define Q9X_CHAIN_PRIORITY 12       /* in:  u16 priority, 0 = keep */
#define Q9X_CHAIN_PATHS   14        /* in:  u16 path count */
#define Q9X_CHAIN_NAME    16        /* in:  u32 module name */
#define Q9X_CHAIN_PARAMS  20        /* in:  u32 parameters */
#define Q9X_CHAIN_MEMSIZE 24        /* in:  u32 additional memory */
#define Q9X_CHAIN_PARSIZE 28        /* in:  u32 parameter size */
#define Q9X_CHAIN_TYLAN   32        /* in:  u16 type/language, 0 = any */

/* Q$Alarm (packed; user state 26 bytes, system state 34 bytes) */
#define Q9X_ALARM_ID      12        /* in/out: u32 alarm ID */
#define Q9X_ALARM_CODE    16        /* in:  u16 0 delete, 1 set, 2 cycle,
                                       3 at time, 4 reset */
#define Q9X_ALARM_TIME    18        /* in:  u32 ticks (bit 31: 1/256 s) or
                                       seconds (at time) */
#define Q9X_ALARM_SIGNAL  22        /* in:  u32 signal (user state) */
#define Q9X_ALARM_FLAGS   22        /* in:  u32 flags (system state) */
#define Q9X_ALARM_ROUTINE 26        /* in:  u32 routine (system state) */
#define Q9X_ALARM_DATA    30        /* in:  u32 its data (system state) */

/* Q$Load */
#define Q9X_LOAD_NAME     12        /* in:  u32 path name of the file */
#define Q9X_LOAD_HEAD     16        /* out: u32 header of the first module */
#define Q9X_LOAD_EXEC     20        /* out: u32 its execution entry */
#define Q9X_LOAD_MODE     24        /* in:  u32 access mode of the open */
#define Q9X_LOAD_TYLAN    28        /* out: u16 type/language */
#define Q9X_LOAD_ATTREV   30        /* out: u16 attributes/revision */
#define Q9X_LOAD_COLOR    32        /* in:  u16 memory type (unused) */

/* Q$Unload */
#define Q9X_UNLOAD_NAME   12        /* in:  u32 module name pointer */
#define Q9X_UNLOAD_TYLAN  16        /* in:  u16 type/language, 0 = any */

/* Q$Suser */
#define Q9X_SUSER_ID      12        /* in:  u32 group.user */

/* Q$Sysid: numbers out, the three strings are copied to caller buffers */
#define Q9X_SYSID_OEM     12        /* out: u32 OEM number */
#define Q9X_SYSID_SERIAL  16        /* out: u32 serial number */
#define Q9X_SYSID_MPU     20        /* out: u32 processor type */
#define Q9X_SYSID_OSTYPE  24        /* out: u32 operating system type */
#define Q9X_SYSID_FPU     28        /* out: u32 FPU type */
#define Q9X_SYSID_ZONE    32        /* out: i32 time zone (minutes) */
#define Q9X_SYSID_RESV1   36
#define Q9X_SYSID_RESV2   40
#define Q9X_SYSID_IDENT   44        /* in:  u32 buffer: system name */
#define Q9X_SYSID_COPYRIGHT 48      /* in:  u32 buffer: copyright text */
#define Q9X_SYSID_EXTRA   52        /* in:  u32 buffer or 0: further text */
#define Q9X_SYSID_TEXT_MAX 80       /* bytes per buffer incl. the NUL */

/* Q$Gmoddr */
#define Q9X_GMODDR_BUFFER 12        /* in:  u32 buffer for 0x60-byte nodes */
#define Q9X_GMODDR_COUNT  16        /* in/out: u32 buffer size / bytes copied */

/* Q$Getmdp */
#define Q9X_GETMDP_EXEC   12        /* in:  u32 buffer: execution directory */
#define Q9X_GETMDP_DATA   16        /* in:  u32 buffer: data directory */

/* Thread create (service 25), editions 1 and 2 */
#define Q9X_THC_ID        12        /* out: u32 thread ID */
#define Q9X_THC_PRIORITY  16        /* in:  u32 priority, 0 = the caller's */
#define Q9X_THC_FLAGS     20        /* in:  u32 bit 0: detached */
#define Q9X_THC_STACK     24        /* in/out: u32 stack top (ESP) */
#define Q9X_THC_ENTRY     28        /* in:  u32 entry address (EIP) */
#define Q9X_THC_ARG       32        /* in:  u32 argument (EAX) */
#define Q9X_THC_TLS       36        /* in:  u32 word exchanged at switches */
#define Q9X_THC_STKSIZE   40        /* in/out (ed. 2): u32 stack to allocate */
#define Q9X_THC_BLOCK2    44        /* block size of edition 2 */

/* Thread exit (service 30) */
#define Q9X_THX_STATUS    12        /* in:  u32 exit status */

/* Thread control (service 42) */
#define Q9X_THCTL_OP      12        /* in:  u32 1 = detach, 2 = exchanged word */
#define Q9X_THCTL_ID      16        /* in:  u32 thread ID */
#define Q9X_THCTL_PTR     20        /* in:  u32 address of the word (op 2) */

/* Q$Mkmdir, Q$Chmdir, Q$Delmdir, Q$Cmdperm, Q$Altmdir */
#define Q9X_MDIR_NAME     12        /* in:  u32 directory path */
#define Q9X_MDIR_PERM     16        /* in:  u16 permissions (MKMDIR, CMDPERM) */
#define Q9X_MDIR_BLOCK    20        /* block size with permissions */

/* Q$Modaddr */
#define Q9X_MODADDR_ADDRESS 12      /* in:  u32 address inside a module */
#define Q9X_MODADDR_HEAD  16        /* out: u32 module header */

/* Q$Gprdbt */
#define Q9X_GPRDBT_BUFFER 12        /* in:  u32 buffer */
#define Q9X_GPRDBT_COUNT  16        /* in/out: u32 bytes */

/* Q$Cpymem */
#define Q9X_CPYMEM_PROCID 12        /* in:  u32 process owning the source */
#define Q9X_CPYMEM_FROM   16        /* in:  u32 source in that process */
#define Q9X_CPYMEM_TO     20        /* in:  u32 destination of the caller */
#define Q9X_CPYMEM_COUNT  24        /* in:  u32 number of bytes */

/* Q$Initdata */
#define Q9X_INITDATA_HEAD 12        /* in:  u32 module header */
#define Q9X_INITDATA_DATA 16        /* in:  u32 static storage (unbiased) */

/* Q$Getsys / Q$Setsys: the value is a union of byte, word and long */
#define Q9X_SYSVAR_OFFSET 12        /* in:  u32 offset in the system globals */
#define Q9X_SYSVAR_SIZE   16        /* in:  u32 1, 2 or 4 */
#define Q9X_SYSVAR_VALUE  20        /* getsys out / setsys in: the value */
#define Q9X_SYSVAR_BLOCK  24        /* size of the block */

/* Q$Irq (system state) */
#define Q9X_IRQ_VECTOR    12        /* in:  u16 vector number */
#define Q9X_IRQ_PRIORITY  14        /* in:  u16 priority, 0 = exclusive */
#define Q9X_IRQ_ENTRY     16        /* in:  u32 routine, 0 = remove */
#define Q9X_IRQ_STATICS   20        /* in:  u32 statics (identifies it) */
#define Q9X_IRQ_SIZE      24

/* Q$Srqmem / Q$Srtmem */
#define Q9X_MEM_PTR       12        /* srq out / srt in: u32 block address */
#define Q9X_MEM_SIZE      16        /* srq in/out, srt in: u32 size */
#define Q9X_MEM_COLOR     20        /* srq in: u16 memory type (unused) */

/*
 * Fork parameter record: 32 bytes at the top of a new process's memory;
 * EAX points to it when the process starts.
 */
#define Q9X_FP_PROCID     0         /* u32 process ID */
#define Q9X_FP_OWNER      4         /* u32 group.user */
#define Q9X_FP_PRIORITY   8         /* u16 priority */
#define Q9X_FP_PATHS      10        /* u16 number of inherited I/O paths */
#define Q9X_FP_PARSIZE    12        /* u32 size of the parameters */
#define Q9X_FP_MEMSIZE    16        /* u32 total initial memory */
#define Q9X_FP_PARAMS     20        /* u32 parameter pointer (= initial ESP) */
#define Q9X_FP_MEMEND     24        /* u32 top of memory */
#define Q9X_FP_MODHEAD    28        /* u32 primary module */
#define Q9X_FP_SIZE       32

/* Q9 debug calls */
#define Q9X_CON_TEXT      12        /* in:  u32 text pointer */
#define Q9X_CON_LENGTH    16        /* in:  u32 length */
#define Q9X_TICKS_VALUE   12        /* out: u32 tick counter */

#endif /* Q9X86_SVCNUM_H */
