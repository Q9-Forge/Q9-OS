//-------------------------------------------------------------------------------------------------
// File:         q9m68k_sysglob.h
//
// Description:  Layout of the system global area and of the exception jump table of the 68k
//               kernel. The offsets are part of the binary interface: existing system modules
//               (I/O manager, file managers, drivers) read and write these fields.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
// 26-12-02| 0.11| Offsets that differ from the reference values marked CONFLICT            | cla
//---------+-----+--------------------------------------------------------------------------+------
//
// Status of each offset (read by the Q$SetSys table tool):
//   [CHECKED]   confirmed by running external modules against this kernel
//   [LISTED]    from the published system call interface, not checked at run time
//   [OPEN]      expected position, not confirmed
//   [CONFLICT]  position or size uncertain, see the note
// From D_CachMode on, most offsets of this kernel lie $348 below the reference values of the
// 68k system (checked on the reference system: D_DevCnt at $8F6 gives its 32 device entries).
// Those entries are marked [CONFLICT: reference offset ...; was ...]; the layout itself is
// unchanged until it is aligned in a separate step.

#ifndef Q9SYSGLOB_H
#define Q9SYSGLOB_H

// System global area
#define Q9_D_ID             0x0000  // sync mark, set after cold start [OPEN]
#define Q9_D_NOSLEEP        0x0002  // nonzero: the system process must not sleep [OPEN]
#define Q9_D_INIT           0x0020  // init module, found by name at boot [CHECKED]
#define Q9_D_CLOCK          0x0024  // address of the tick routine [OPEN]
#define Q9_D_TCKSEC         0x0028  // ticks per second [OPEN]
#define Q9_D_YEAR           0x002A  // year [OPEN]
#define Q9_D_MONTH          0x002C  // month [OPEN]
#define Q9_D_DAY            0x002D  // day [OPEN]
#define Q9_D_COMPAT         0x002E  // compatibility flags 1, copied from init module offset $68 [CHECKED]
#define Q9_D_FPU            0x002F  // FPU type: 0 none, 1 68881, 2 68882, 40 68040, 60 68060 [OPEN]
#define Q9_D_JULIAN         0x0030  // day number [OPEN]
#define Q9_D_SECOND         0x0034  // seconds left until midnight [OPEN]
#define Q9_D_SYSCONF        0x0038  // system configuration flags, copied from init module offset $7A [CHECKED]
#define Q9_D_IRQFLAG        0x003A  // interrupt state flag [OPEN]
#define Q9_D_UNKIRQ         0x003B  // count of unknown interrupts in a row [OPEN]
#define Q9_D_MODDIR         0x003C  // module directory: start and end pointer [CHECKED]
#define Q9_D_PRCDBT         0x0044  // process descriptor table [CHECKED]
#define Q9_D_PTHDBT         0x0048  // path descriptor table [OPEN]
#define Q9_D_PROC           0x004C  // current process descriptor [CHECKED]
#define Q9_D_SYSPRC         0x0050  // system process descriptor [CHECKED]
#define Q9_D_TICKS          0x0054  // running tick count [OPEN]
#define Q9_D_FPROC          0x0058  // process whose context is in the FPU registers [CHECKED]
#define Q9_D_ABTSTK         0x005C  // abort stack pointer for system-state bus traps [OPEN]
#define Q9_D_SYSSTK         0x0060  // system interrupt stack pointer [OPEN]
#define Q9_D_SYSROM         0x0064  // boot ROM entry (console output through its service table) [CHECKED]
#define Q9_D_EXCJMP         0x0068  // exception jump table (Q9_T_* below) [CHECKED]
#define Q9_D_TOTRAM         0x006C  // total RAM found by the boot ROM (D0 at entry) [CHECKED]
#define Q9_D_MINBLK         0x0070  // smallest block per process [OPEN]
#define Q9_D_FREMEM         0x0074  // head of the free memory list [OPEN]
#define Q9_D_BLKSIZ         0x007C  // smallest system block size [OPEN]
#define Q9_D_DEVTBL         0x0080  // I/O device table [OPEN]
#define Q9_D_SPURIRQ        0x0084  // count of spurious interrupts [OPEN]
#define Q9_D_AUTIRQ2        0x0088  // polling heads of on-chip autovector interrupts (68070) [OPEN]
#define Q9_D_VCTIRQ         0x00A4  // pointers of vectored interrupt devices [CONFLICT: size and position uncertain]
#define Q9_D_SYSDIS         0x03A4  // system-state service dispatch table [CHECKED]
#define Q9_D_USRDIS         0x03A8  // user-state service dispatch table [CHECKED]
#define Q9_D_ACTIVQ         0x03AC  // head of the active process queue [CONFLICT: the kernel uses its own queue head, see q9m68k_sched.c]
#define Q9_D_SLEEPQ         0x03B4  // head of the sleep queue [OPEN]
#define Q9_D_WAITQ          0x03BC  // head of the wait queue [OPEN]
#define Q9_D_ACTAGE         0x03C4  // aging counter of the active queue [CHECKED]
#define Q9_D_MPUTYP         0x03C8  // CPU type found at boot (D1 at entry) [CHECKED]
#define Q9_D_EVTBL          0x03CC  // start and end of the event table [OPEN]
#define Q9_D_EVID           0x03D4  // next event id [OPEN]
#define Q9_D_SPUMEM         0x03D8  // SPU globals (0 = not active) [OPEN]
#define Q9_D_ADDRLIM        0x03DC  // highest address found at start [OPEN]
#define Q9_D_COMPAT2        0x03E0  // cache compatibility flags, copied from init module offset $69 [CHECKED]
#define Q9_D_SNOOPD         0x03E1  // nonzero if all data caches are coherent [OPEN]
#define Q9_D_PROCSZ         0x03E2  // size of a process descriptor, from the init stack size [CHECKED]
#define Q9_D_POLTBL         0x03E4  // polling heads of autovector interrupts [OPEN]
#define Q9_D_ARENA          0x03FC  // arena control block; head/tail at +$8/+$C, self-referencing at boot [CHECKED]
#define Q9_D_FREEMEM        0x0404  // head of the free list, part of the arena control block (+$8) [OPEN]
#define Q9_D_IPID           0x040C  // multiprocessor id [OPEN]
#define Q9_D_CPUS           0x0410  // CPU descriptor list heads [OPEN]
#define Q9_D_IPCMD          0x0414  // inter-processor command queue [OPEN]
#define Q9_D_CACHMODE       0x041C  // CACR cache mode (68020..68060) [CONFLICT: reference offset $764; was OPEN]
#define Q9_D_DISINST        0x0420  // nesting of instruction cache disabling [CONFLICT: reference offset $768; was OPEN]
#define Q9_D_DISDATA        0x0424  // nesting of data cache disabling [CONFLICT: reference offset $76C; was OPEN]
#define Q9_D_CLKMEM         0x0428  // static data of the tick thread [CONFLICT: reference offset $770; was OPEN]
#define Q9_D_TICK           0x042C  // current tick count [CONFLICT: reference offset $774; was OPEN]
#define Q9_D_TSLICE         0x042E  // ticks per time slice [CONFLICT: reference offset $776; was OPEN]
#define Q9_D_SLICE          0x0430  // ticks left of the current time slice [CONFLICT: reference offset $778; was OPEN]
#define Q9_D_ELAPSE         0x0434  // ticks until the system process wakes up [CONFLICT: reference offset $77C; was OPEN]
#define Q9_D_THREAD         0x0438  // system thread queue (immediate / absolute time) [CONFLICT: alarm queues are at $774/$77C]
#define Q9_D_ALARTH         0x0440  // timed alarm threads (relative time) [CONFLICT: see Q9_D_THREAD]
#define Q9_D_SSTKLM         0x0448  // lower limit of the system interrupt stack [CONFLICT: reference offset $790; was OPEN]
#define Q9_D_FORKS          0x044C  // number of active (forked) processes [CONFLICT: reference offset $794; was OPEN]
#define Q9_D_BOOTRAM        0x0450  // RAM size found by the boot ROM scan [CONFLICT: reference offset $798; was OPEN]
#define Q9_D_FPUSIZE        0x0454  // largest FPU state frame [CONFLICT: reference offset $79C; was CHECKED]
#define Q9_D_FPUMEM         0x0458  // globals of the FPU emulator [CONFLICT: reference offset $7A0; was CHECKED]
#define Q9_D_IOGLOB         0x045C  // hardware-dependent system I/O flags [CONFLICT: reference offset $7A4; was OPEN]
#define Q9_D_DEVSIZ         0x055C  // size of a device table entry [CONFLICT: reference offset $8A4; was LISTED]
#define Q9_D_MINPTY         0x055E  // minimum priority [CONFLICT: reference offset $8A6; was LISTED]
#define Q9_D_MAXAGE         0x0560  // maximum age [CONFLICT: reference offset $8A8; was LISTED]
#define Q9_D_SIEZE          0x0562  // process that holds the CPU exclusively [CONFLICT: reference offset $8AA; was OPEN]
#define Q9_D_CIGAR          0x0564  // rough size estimate of globals, processes and modules [CONFLICT: reference offset $8AC; was OPEN]
#define Q9_D_MOVEMIN        0x0568  // minimum count for DMA/move16 memory operations [CONFLICT: reference offset $8B8; was OPEN]
#define Q9_D_PREEMPT        0x056C  // system-state preemption lock (0 = allowed) [CONFLICT: reference offset $8BC; was OPEN]
#define Q9_D_FDISPQ         0x0570  // fast dispatch queue [CONFLICT: reference offset $8C0; was OPEN]
#define Q9_D_FDISP          0x0574  // insert routine of the fast dispatch queue [CONFLICT: reference offset $8C4; was OPEN]
#define Q9_D_PROFMEM        0x0578  // profiler memory [CONFLICT: reference offset $8C8; was OPEN]
#define Q9_D_FIRQVCT        0x0594  // fast interrupt routine/data table [CONFLICT: reference offset $8E4; was OPEN]
#define Q9_D_VCTJMP         0x0598  // saved fast interrupt vectors [CONFLICT: reference offset $8E8; was OPEN]
#define Q9_D_SYSDBG         0x059C  // system debugger entry (boot ROM service table +$10) [CONFLICT: reference offset $8EC; was CHECKED]
#define Q9_D_DBGMEM         0x05A0  // system debugger memory [CONFLICT: reference offset $8F0; was OPEN]
#define Q9_D_DBGFLG         0x05A4  // system debugger active flag [CONFLICT: reference offset $8F4; was OPEN]
#define Q9_D_ALLOCTYPE      0x05A5  // type of the memory allocator [CONFLICT: reference offset $8F5; was CHECKED]
#define Q9_D_DEVCNT         0x05A6  // number of system devices [CONFLICT: reference offset $8F6; was OPEN]
#define Q9_D_CACHE          0x05A8  // head of the disk cache buffer [CONFLICT: reference offset $8F8; was OPEN]
#define Q9_D_NUMSIGS        0x05AC  // default maximum signal queue depth [CONFLICT: reference offset $8FC; was OPEN]
#define Q9_D_PRCDESCSTACK   0x05AE  // default stack size of a process descriptor [CONFLICT: reference offset $8FE; was OPEN]
#define Q9_D_FDISPSYS       0x05B0  // system fast dispatch block [CONFLICT: reference offset $900; was OPEN]
#define Q9_D_KERTYP         0x05D0  // kernel type (development or atomic) [CONFLICT: reference offset $930; was CHECKED]
#define Q9_D_INIRQ          0x05D1  // flag: in interrupt context [CONFLICT: reference offset $931; was OPEN]
#define Q9_D_FIRQOFF        0x05D2  // fast interrupts: offset to the stack frame [CONFLICT: reference offset $932; was OPEN]
#define Q9_D_IRQOFF         0x05D3  // interrupts: offset to the stack frame [CONFLICT: reference offset $933; was OPEN]
#define Q9_D_IRQSPOFF       0x05D4  // interrupts: offset to the interrupt stack pointer [CONFLICT: reference offset $934; was OPEN]
#define Q9_D_MBAR           0x05D8  // module base address (CPU32 family) [CONFLICT: reference offset $938; was OPEN]
#define Q9_D_CRYSTAL        0x05DC  // boot flags [OPEN]
#define Q9_D_IDLE           0x05E0  // callout routine of the idle loop [CONFLICT: reference offset $940; was OPEN]
#define Q9_D_IDLEDATA       0x05E4  // data pointer of the idle callout [CONFLICT: reference offset $944; was OPEN]
#define Q9_D_SWITCHES       0x05E8  // context switch count (idle check) [CONFLICT: reference offset $948; was OPEN]
#define Q9_D_IRQHEADS       0x0600  // interrupt head areas (kernels without MSP) [CONFLICT: reference offset $960; was OPEN]
#define Q9_D_ALMQ1          0x0774  // alarm queue 1, set up as an empty ring at boot [CHECKED]
#define Q9_D_ALMQ2          0x077C  // alarm queue 2 (interval alarms), same layout [CHECKED]
#define Q9_D_UNKN8A6        0x08A6  // word copied from init module offset $5E, meaning open [OPEN]
#define Q9_D_UNKN8A8        0x08A8  // word copied from init module offset $60, meaning open [OPEN]
#define Q9_D_BOOTFLAGS      0x093C  // boot flags (D3 at entry): bit 4 = interrupts already masked by the caller; bit 3 = take the first init module found instead of the highest revision [CHECKED]
#define Q9_D_END          0x1000

// Exception jump table (base: *Q9_D_ExcJmp)
#define Q9_T_COLDSP         0x0000  // reset: initial supervisor stack pointer [LISTED]
#define Q9_T_COLDPC         0x0004  // reset: initial program counter [LISTED]
#define Q9_T_BUSERR         0x0008  // bus error [LISTED]
#define Q9_T_ADDERR         0x000C  // address error [LISTED]
#define Q9_T_ILLINS         0x0010  // illegal instruction [LISTED]
#define Q9_T_ZERDIV         0x0014  // integer divide by zero [LISTED]
#define Q9_T_CHK            0x0018  // CHK/CHK2 instruction [LISTED]
#define Q9_T_TRAPV          0x001C  // TRAPV/TRAPcc/FTRAPcc instruction [LISTED]
#define Q9_T_PRIV           0x0020  // privilege violation [LISTED]
#define Q9_T_TRACE          0x0024  // trace exception [LISTED]
#define Q9_T_E1010          0x0028  // line 1010 emulator (A-line) [LISTED]
#define Q9_T_E1111          0x002C  // line 1111 emulator (F-line) [CHECKED]
#define Q9_T_CPROTO         0x0034  // coprocessor protocol violation [LISTED]
#define Q9_T_STKFMT         0x0038  // stack frame format error [LISTED]
#define Q9_T_UNIRQ          0x003C  // uninitialized interrupt vector [LISTED]
#define Q9_T_SPURIO         0x0060  // spurious interrupt [LISTED]
#define Q9_T_AUTIRQ         0x0064  // autovector interrupts level 1-7 [LISTED]
#define Q9_T_TRAP           0x0080  // TRAP #0-#15 (system calls: TRAP #0 at offset 0) [CHECKED]
#define Q9_T_FPUNORDC       0x00C0  // FP: branch/set on unordered condition [CHECKED]
#define Q9_T_FPINXACT       0x00C4  // FP: inexact result [CHECKED]
#define Q9_T_FPDIVZER       0x00C8  // FP: divide by zero [CHECKED]
#define Q9_T_FPUNDRFL       0x00CC  // FP: underflow [CHECKED]
#define Q9_T_FPOPRERR       0x00D0  // FP: operand error [CHECKED]
#define Q9_T_FPOVERFL       0x00D4  // FP: overflow [CHECKED]
#define Q9_T_FPNOTNUM       0x00D8  // FP: signalling NaN [CHECKED]
#define Q9_T_FPUNDATA       0x00DC  // FP: unimplemented data type [CHECKED]
#define Q9_T_MMUCONF        0x00E0  // PMMU configuration error [LISTED]
#define Q9_T_AUTIRQ2        0x00E4  // 68070 on-chip autovector interrupts level 1-7 [OPEN]
#define Q9_T_VCTIRQ         0x0100  // vectored interrupts (user defined) [LISTED]
#define Q9_T_END          0x400

#endif // Q9SYSGLOB_H
