# Contract kernel ↔ I/O manager ↔ file managers (x86) – draft

This document defines how the x86 kernel, the I/O manager (IOMan) and the
file managers work together. It is implemented in `ioman/ioman_common/`, with x86 entry code in `ioman/ioman_x86/`.
**Status: draft for joint review.**

German version: [contract_x86_de.md](contract_x86_de.md)

Every item has a status:

- **fixed** – already implemented that way in the x86 kernel or given by
  the interface, with a reference
- **open** – must be settled before the IOMan relies on it

The data structures are in `include/q9io_x86.h`, `include/q9module_x86.h`
and `include/q9fman_x86.h`.

## 1. Starting the IOMan

| Item | Definition | Status |
|---|---|---|
| Module | system module (type `Q9_MT_SYSTEM`, attribute `Q9_MA_SUPER`), name from the init module (field at `0x30`) | fixed (`q9k_initmod.c`, `q9k_main.c`) |
| Call | the kernel starts the IOMan like every system module: EAX = system globals, EBX = static storage (also on the stack); result in EAX, 0 = started | fixed (`Q9X_NativeModuleEntry`) |
| Time | after `preio` and the extension modules, before the first process | fixed (`q9k_main.c`) |
| Start paths | When it starts, the IOMan opens the console of the init module (field `+0x20`) for the system process as its paths 0, 1 and 2 (one path, three images) and makes the system device (field `+0x1C`) its data and execution directory; the first process inherits both through `Q$IOFork`. A device that is missing is left out | fixed (trace of the existing IOMan at its start; `pd` and `pd -x` show `/hc1` afterwards) |
| Path table | number of entries from the init module (u16 at `0x3E`) | fixed (`q9k_initmod.c`) |

## 2. I/O services

| Item | Definition | Status |
|---|---|---|
| Numbers | `Q$AllPD` 128 … `Q$WritLn` 165 (range from 128) | fixed (x86 interface) |
| Installation | at start the IOMan installs its services with `Q$SSvc` in the tables for user and system state | fixed (`Q$SSvc` in the kernel) |
| Calling a service routine | EAX = parameter block, EBX = data pointer of the routine, on the stack the process descriptor and the caller's register frame; result: error number in EAX; every register except ESP and EBP may change | fixed (`Q9X_NativeService`) |
| Without IOMan | I/O services return `QErr$UnkSvc` (0xD0) | fixed (test module `q9io`) |
| Service tables | The IOMan registers two tables: the 16 path services (`Q$Attach` 150 … `Q$WritLn` 165) in both; user state only: `Q$CIOProc` (141); system state only: `Q$GetPD` (129), `Q$IODel` (130), `Q$IOFork`, `Q$IOExit`, `Q$GIOProc` (140), `Q$TranPN` (142); in both: `Q$SGetSt` (145), `Q$GetDL` (147), `Q$Alias` (144), `Q$RdAlst` (146), `Q$Config` (166). A service missing from the caller's table returns `QErr$UnkSvc`. Block edition 1, only `Q$Dup` also 2; the kernel rejects another edition with `QErr$Param` (0xE1) | fixed (tables in the existing IOMan at 0x3D14: 22 records for user state, 27 for system state; `q9iosv`) |
| Alias list | `Q$Alias` (144) and `Q$RdAlst` (146), in both tables. The list is system-wide and lives in system memory. An alias stands for the first element of an absolute name (`/xx/file` with `/xx` for `/t1` becomes `/t1/file`); it is resolved for `Q$Open`, `Q$Create`, `Q$ChgDir`, `Q$MakDir`, `Q$Delete` and `Q$Attach`, without regard to case, also aliases of aliases. `Q$Alias` appends a new alias, replaces the target of one that exists at its place, and deletes it for a target of 0 (unknown alias: `QErr$BPNam`). `Q$RdAlst` writes the list from its start as `name\0target\0` per entry (name without `/`), whole entries only; the count becomes the length of the whole list, at most the size of the buffer | fixed (`q9ioal` and the `alias` command with the shell, as with the existing IOMan) |
| `Q$Config` (166), extended path table | In both tables. Only code `IC_PATHSZ` (1): the parameter points to the number of local paths beyond the first 32. The IOMan sets up `Q9_IoProc.ext_path_table` for them (system memory, 4-byte entries; `ext_paths` = block size / 4 after the kernel's rounding, 33 → 36), copies the entries when it grows, and frees the table when the process ends. Same size: no change; smaller: `QErr$Param`; other code: `QErr$UnkSvc`. Local path numbers 32 … 31 + `ext_paths` are in the table; `Q$Open`/`Q$Dup` take the lowest free number, also there | fixed (`q9iocf`; given the value instead of a pointer, the existing IOMan reads a low address and reserves random sizes) |
| `Q$TranPN`, `Q$CIOProc`, `Q$IODel` | `Q$TranPN`: the system path number of a local path of a process (`QErr$BPNum` when it is not open). `Q$CIOProc`: a copy of the I/O process descriptor of a process, at most the bytes wanted; process ID 0 is not the caller here (`QErr$IPrcID`, 0xE0). `Q$IODel`: `QErr$ModBsy` (0xD1) while a device uses the module as file manager, driver or descriptor. `Q$SGetSt` is `Q$GetStt` with a system path number | fixed (`q9iosv`, `q9iol t<n>`; the x86 kernel does not call `Q$IODel` so far) |
| Path numbers in system state | callers in system state (privilege 0 in the code selector of the register frame; system modules, file managers, the kernel itself) use system path numbers: `Q$Open`/`Q$Create` return the number in the path table, read, write, status and `Q$Close` take it; `Q$Dup` returns the same number with one more image. User state: local numbers 0 … 31 from `Q9_IoProc.paths` | fixed (`q9iol` in system state: the existing IOMan returns path 1 there instead of 0, a child without inherited paths reaches it through that number) |
| Parameter blocks | layout per service (`Q$Open`: name, mode, path returned …), packed to 2 bytes | fixed (`include/q9iosvc_x86.h` with field check; used by `ioman_x86`) |

## 3. Processes

| Item | Definition | Status |
|---|---|---|
| `Q$Iofork` (132) | the kernel calls it in system state for every new process: parent ID (+12), child ID (+16), number of paths to inherit (+20) | fixed (`q9k_task.c`, `Q9X_IOFORK_*`) |
| `Q$Ioexit` (133) | at process end: process ID (+12), first path to close (+16); bit 31 = keep the paths (`Q$Chain`) | fixed (`Q9X_IOEXIT_*`, `Q9_IOEXIT_KEEP_PATHS`) |
| I/O data of the process | pointer to the `Q9_IoProc` in the process data record at `+0x24`; it belongs to the IOMan | fixed (`Q9X_PDA_IO`) |
| Who sets the pointer? | the IOMan in `Q$Iofork` (it creates the `Q9_IoProc`), released in `Q$Ioexit`; the kernel never writes the field | fixed (observed: `Q$GIOProc` returns the pointer found in the process data record at `+0x24`; kernel code does not touch `Q9X_PDA_IO`) |
| Threads | The threads of a process share its I/O process descriptor: a path a thread opens is in the same path table and any thread can close it. `Q9_IoProc.path_threads[]`, `exec_dir_thread` and `data_dir_thread` ("representative process threads" in the original) stay 0 | fixed (`q9iothr`: the existing IOMan sets none of the fields, also after `Q$Open` and `Q$ChgDir` of a second thread) |

## 4. Devices and paths (inside the IOMan)

| Item | Definition | Status |
|---|---|---|
| Device list | doubly linked list of `Q9_DevList` in the static storage of the IOMan; programs get it with `Q$GetDL` (147: first entry at +12, the others through `next`) | fixed (`q9iod`: the attached device is found through `Q$GetDL` with both IOMans) |
| Path table | system-wide table of path descriptors, size from section 1 | fixed (principle), layout internal |
| Sync words | `Q9_IoProc.sync` = `0x496F496F` ("IoIo", `Q9_IOPROC_SYNC`); the existing IOMan leaves `Q9_DevList.sync` at 0, so file managers do not rely on it | fixed (observed with `ioman`/`scf`) |
| Locks | `Q9_DevList.lock` and `Q9_PathCom.lock` are 16-byte lock records like those of the kernel (`Q$CrLk` … `Q$RelLk`, 134–137); the owner at `+4` is a process ID (`Q9_Lock.owner` is `Q9_ProcessId`); the device uses the kernel lock in `lock_id`. The IOMan holds `Q9_PathCom.lock` during every file manager call on the path (open, create, `Q$ChgDir`, `Q$MakDir`, `Q$Delete`, read, write, status, close) with `Q$AcqLk`/`Q$RelLk`; a second process on the same path waits, also when the file manager sleeps inside the call. A lock the caller already holds (nested call) is neither taken again nor released. `Q9_PathCom.cur_process` names the caller and keeps that value afterwards. The IOMan does not take the device locks for path calls. The IOMan sets `Q9_PD_SYSTATE` in `Q9_PathCom.state` for every call by the state of the caller (SCF and rbf evaluate the bit). When a process ends while it sleeps inside a file manager call, `Q$IOExit` hands its path locks on first | fixed (`q9iol`: while the child waits in `ReadLn` the path lock belongs to the child, afterwards it is free; device locks free; both as with the existing IOMan, which also sleeps and wakes for it) |
| Device descriptor | I/O part `Q9_DevDesc` at the `exec` offset of the descriptor; constants of file manager and driver follow | fixed (`q9io_x86.h`) |
| Static storage | the IOMan allocates the static storage of file manager, driver and logical unit (size `data` of the module) and fills it with `Q$InitData`; `fm_globals`/`drv_globals` = start of the block, `fm_static`/`drv_static`/`unit_static` = start + `share` of the module (for the file manager: its dispatch table); then the IOMan calls the `exec` entry of the file manager once (EBX = globals, no argument, EAX = 0 ready); the driver is initialised by the file manager in its attach entry. **Shared** are: the storage of the file manager by all devices of that file manager (set up and initialised with the first one), that of the driver by devices with the same driver at the same port, that of the logical unit by devices with the same driver, port and unit number; it is freed with the last of these devices. A descriptor without a driver name (`pipe`) has no driver | fixed (milestone 2 with `rbf`/`ram`; sharing observed with the existing IOMan: `spf` shared for `ip0`/`spne0`, `scf` for `t1`/`t2`, `sc16550` not for `t1`/`t2` (other ports), `pkdvr` and the unit of the pseudo terminals `pkm`/`pks` shared; without sharing SPF starts `spf_rx` twice and pkman reports `E_DEADLK`) |
| Device users | `intended_users` counts users (every `Q$Attach`, every path); `use_count` counts open paths. Every attach of a known device calls the attach entry again, every release calls the detach entry; the device ends when `intended_users` reaches 0 without open paths. A RAM disk therefore keeps its files only while someone holds it (`Q$Attach`) | fixed (milestone 2) |
| Device lock | `lock_id` points to a lock of its own (here from `Q$CrLk`); the embedded `lock` stays empty. The IOMan does not take the device lock around attach and detach. A new device is in the device list only after the attach entry; two first attaches of one device at the same time could not be brought about with the existing file managers: rbf does not sleep in its attach (only when opening), SPF less than one tick | fixed (as observed with the existing IOMan; `q9iodl` with `/h0` and with `/ip0`: parent and child attach at the same time and get the same device table entry with both IOMans) |
| `Q9_DevList.cur_process` | caller of the last attach (entered before the attach entry), 0 after a detach; `Q$Open`/`Q$Close` each contain an attach/detach | fixed (`q9iol t<n>`, as with the existing IOMan) |
| Non-sharable devices | mode bit "non-sharable" without "directory": only one open path | fixed (principle) |

## 5. IOMan ↔ file manager

| Item | Definition | Status |
|---|---|---|
| Dispatch table | in the static storage of the file manager (`fm_static`) at the `share` offset: count, then up to 16 **absolute** entry addresses in the order of `q9fman_x86.h` | fixed (manual; observed with `scf`: `share` = 0, count 16, addresses inside the module) |
| Parameters | two: the caller's parameter block and the path descriptor; for Attach/Detach the device table entry | fixed |
| Calling convention | 1st parameter (parameter block) in EAX, 2nd parameter (path descriptor or device table entry) on the stack; result (error number) in EAX; EBX = global static data of the file manager (`fm_globals`) | fixed (Ultra C Processor Guide, chapter "Pentium and 80x86": "Register Usage", "Passing Arguments to Functions") |
| Preserved registers | not documented; the IOMan saves everything except EAX before the call and restores ESP itself afterwards | fixed (precaution as in `Q9X_NativeService`) |
| Path name | `Q9_PathCom.name_part` points to the **full** path name (`/t1`); the file manager parses it itself (SCF returns `QErr$BPNam` when it gets only the rest after the device name) | fixed (milestone 1 with `scf`) |
| Device name | The device name of an absolute name ends at the first character that is not a name character (letters, digits, `_`, `.`, `$`, as with `Q$PrsNam`): `/hc1@` (the whole device) and `/ip0#1` (SPF) name the devices `hc1` and `ip0`; the file manager reads the rest from the full name | fixed (`dir` opens `/hc1@`, SPF `/ip0#1`; the existing IOMan parses with `Q$PrsNam`) |
| Close | on every `Q$Close` the IOMan first lowers `open_count`, then calls the close entry of the file manager; the file manager frees its own resources (SCF: a 256-byte buffer per open) when the count is zero; the IOMan releases the path descriptor only then | fixed (milestone 1 with `scf`; otherwise 256 bytes leak per path) |
| `Q$GIOProc` | process ID 0 means the calling process (SCF calls it that way in its close entry) | fixed (milestone 1 with `scf`) |
| `Q$GetStt` `SS_DEVTYPE` (0x2F) | answered by the IOMan itself, not by the file manager: the parameter points to two u16, device type and device class from the path descriptor; all other codes go to the file manager | fixed (child program `echo` asks for it on its paths; SCF does not know the code) |
| `Q$GetStt` `SS_DEVNAME` (0x0E) | answered by the IOMan itself: the parameter points to a block whose first u32 is the buffer; it receives the name of the device descriptor without `/` and with its NUL (for a caller in user state the IOMan checks the length of the name with `Q$ChkMem`) | fixed (`q9iogs`; `pd` and `dir` ask for it; rbf does not know the code) |
| `Q$GetStt`/`Q$SetStt` `SS_PATHOPT` (0) | go to the file manager; the parameter points to `{u32 size, pointer to buffer}` (`gs_popt_pb`). The file manager needs at least the size of its options and writes the copied size back into the first field: SCF 0x1A2 bytes (below that `QErr$Param`, 0xE1), rbf 88 bytes (below that 0xB2, "buffer too small") | fixed (`q9iot` with 420 bytes, `q9iod` with 128 bytes, with both IOMans; limits 0x1A2/0x1A1 and 88/87 checked) |
| `Q$Dup` | the new local number refers to the same system path; edition 1 takes the lowest free number, edition 2 the wanted one (a path open there is closed first). For every further image of a path – `Q$Dup`, a path or default directory inherited by a child, the start paths 1 and 2 – the IOMan raises `open_count` and then calls the dup entry of the file manager with the path lock held (without one there is nothing to do) | fixed (test module `q9iot`; `q9iopp`: pipeman counts the users of a pipe there; without the call the first close of a child frees a pipe the parent still reads) |
| Callback | `Q9_PathCom.callback` with the codes `Q9_IOCB_*` when `Q9_PD_CALLBACK` is set; with it a file manager gives up the path lock while it waits for another lock | deliberately **not offered**: the existing IOMan sets `Q9_PD_CALLBACK` and enters a callback (`q9iol`), but none of the existing file managers (`cdfm`, `nullfm`, `pcf`, `pipeman`, `pkman`, `rbf`, `scf`, `spf`) reads `pd_callback` (+0x44) or tests the bit. Without a user, neither the calling convention nor the effect could be checked; our IOMan therefore sets only `Q9_PD_SYSTATE` |
| Waiting inside a file manager | A file manager that waits for another process on the **same path** gives up the path lock while it sleeps; otherwise the other process waits for ever in the `Q$AcqLk` of the IOMan. Example: reader and writer of an anonymous pipe share one path (`a ! b` in the shell), and the read waits for data. The existing `pipeman` does it without a kernel service, like `F$WaitLk` of OS-9000: it hands `Q9_PathCom.lock` to its first waiter (owner = its ID, `Q$AProc`) or frees it (owner 0), queues itself in the lock by priority, sleeps with `Q$Sleep` (0 ticks) and finds itself the owner when it wakes – the `Q$RelLk` of the other side hands the lock over. Woken without the lock (signal), it returns 0xE9 with the signal. The IOMan releases the lock after the call as usual | fixed (`q9iopp` step `readln-b`: the read waits in `pipeman` until child "d" writes through the same path; same with both IOMans; trace: `Q$Sleep` of the reader while it holds the lock, then `Q$AcqLk` of the child succeeds) |
| Relative names | a name without `/` uses the default directory of the caller: `Q9_IoProc.exec_dir` with the execution bit (4) in the mode, else `data_dir`; the device of that path is attached again by its descriptor name, `Q9_PathCom.dir_path` points at the directory path; the name goes to the file manager unchanged; no default directory: `QErr$BPNam` | fixed (test module `q9iod`) |
| `Q$ChgDir` | path through the chgdir entry of the file manager, kept open as `exec_dir` (execution bit) or `data_dir`; the previous one is closed | fixed (`q9iod`) |
| `Q$MakDir`, `Q$Delete` | path set up only for the makdir/delete entry with the caller's block, released again whatever the result | fixed (`q9iod`) |
| `Q$Create` of an existing name, `Q$Seek`, `SS_POS`, `SS_SIZE` | go to the file manager with the caller's block unchanged (mode and permissions included). rbf of OS-9000 creates an existing file again, empty, unless the mode has `FAM_NOCREATE` (0x400; then `E$CEF`, 0xDA); `SS_POS` and `SS_SIZE` take a block `{u32 value}`, `Q$SetStt` with `SS_SIZE` truncates | fixed (`q9iod`: position, seek, size, truncate to 4 bytes, both kinds of create, with both IOMans) |
| `Q$Attach`, `Q$Detach` | user services: attach returns the device table entry at +18; detach gives back one user (with open paths first `intended_users` = `use_count`) | fixed (`q9iod`) |
| `Q$IOFork`, `Q$IOExit` | the child inherits `exec_dir`/`data_dir` as further images (`open_count` + 1); at exit they are closed like the paths | fixed |

## 6. File manager ↔ driver

Different for every file manager (SCF, RBF …); not the IOMan's business.
Follows with `include/q9scf_x86.h` and `include/q9rbf_x86.h` once we write
our own file managers.

## 7. First milestone

With our kernel, our IOMan and the **existing** modules `scf`, `picsub`,
`sc16550` and `t1`: the test module `q9io` opens `/t1`, writes a line and closes the
path. **Reached** (PR #15): `q9io` writes `q9io: hello through SCF`, the test
ends without a memory leak and behaves like the existing IOMan.

## 8. Tests

`kernel/kernel_x86/run_qemu_orig.sh` with `<ioman> scf picsub sc16550 t1`:

- `q9io` – open, write, close
- `q9io` with `Q9X_PARAMS="echo hello from echo"` and the modules `echo csl` – child program on three inherited paths
- `q9iot` with `Q9X_INPUT="hello\rxyz"` – open, `Q$Dup`, `Q$WritLn`, `Q$GetStt`/`Q$SetStt`, `Q$ReadLn`, `Q$Write`, `Q$Read`, two closes; every step is printed with its error number
- `q9iod` with the modules `rbf ram r0` – RAM disk: `Q$Attach`, create/write/read a file, its path options, position, `Q$Seek`, size and truncation, create of an existing name (with and without `FAM_NOCREATE`), `Q$MakDir`, `Q$ChgDir`, create/open/delete by relative names, `Q$Delete`, `Q$Detach` (milestone 2)

- `q9iol` (system state) with `Q9X_INPUT='hello\r'` and `Q9X_INPUT_DELAY=4`, with `Q9X_PARAMS=s` as a cross-check through a second path of its own – path lock and `cur_process` during and after a file manager call that sleeps; device locks

- `q9iosv` – service tables: services for system state only called from user state, `Q$CIOProc`, `Q$SGetSt`, block edition 2 for `Q$Close`; the child `q9iol t<n>` checks `Q$TranPN`, `Q$GIOProc` and `Q$IODel` in system state
- `q9iothr` – thread fields: a second thread opens a path (with `Q9X_PARAMS=d` and the modules `rbf ram r0`: changes the execution directory); `Q$CIOProc` shows the fields
- `q9ioal` – alias list: define, read (also with a small buffer), open and attach through aliases, define again, delete
- `q9iocf` – `Q$Config` `IC_PATHSZ`: how many duplicates are possible without and with an extended path table (16, same size, smaller, 33), unknown code
- `q9iogs` (with `rbf ram r0`) – device-independent status codes on `/t1` and on a file of `/r0`
- `q9iopp` (with `pipeman pipe`) – pipe: write, read, duplicate, a child writes through the inherited pipe; a read that waits until a second child writes through the same path
- `q9iomp` – buffer checks: writing from the kernel, reading into module code, path options into the kernel, `Q$CIOProc` into module code
- `q9iodl` – two attaches of one device at the same time: `/h0` (rbf on the disk, `Q9X_COMPARE_DISK`) and with `Q9X_PARAMS=s` `/ip0` (SPF after `mbinstall`)

`ioman/ioman_x86/run_compare.sh` (with `Q9X_ORIG_DIR`) runs all tests with both IOMans and compares the step lines, the test result and a memory leak the kernel reports. All end with the same output as with the existing IOMan; only the lines of the deliberately not offered callback (item 8) and of the buffer check of `Q$CIOProc` (item 12) are left out.

## 9. Practical test with the original system

With the existing OS-9000 disk image and the original `init` (`Q9X_BOOT=orig`, console on COM1 with
`Q9X_CONSOLE=/t1`, see `kernel/kernel_x86/README.md`) the system runs with our IOMan as with the
existing one:

- start of the shell `mshell` with the alias `/dd`, `chd`/`chx`, directories of `/hc1` and
  `/dd/SYS`, `pd`, a pipe in the shell (`echo … ! count`), output redirection, `copy`, `del` and
  `list` on the disk – the same output as with the existing IOMan, the same memory left at the end;
- with the unchanged start line and the SPF network (NE2000 `ne2k_isa,iobase=0x340,irq=9`,
  `Q9X_HOSTFWD=2323:23,2121:21` and `pkman pkdvr pk telnetd telnetdc ftpd ftpdc login` in the
  boot file): telnet from outside with login, `procs`, `dir` and logout on a pseudo terminal; FTP
  with login, `SYST`, `PWD`, `LIST` and `RETR` in active mode (`SYS/motd` arrives with the same
  checksum) – output as with the existing IOMan except for time values.

## Open items – overview

1. ~~Parameter blocks of the I/O services~~ – settled, see section 2
2. ~~Calling convention of the file manager entries~~ – settled, see section 5
3. ~~Sync words~~ – settled, see section 4
4. ~~Confirm where device list and path table live~~ – settled, see section 4 (`Q$GetDL`, `Q$GetPD`)
5. ~~Who sets the I/O pointer~~ – settled, see section 3
6. ~~Role of the thread fields in `Q9_IoProc`~~ – they stay 0, as with the existing IOMan, see section 3
7. ~~Locks: owner field and taking the locks around file manager calls~~ – process ID; the IOMan holds the path lock during every file manager call, see section 4
8. ~~Callback~~ – deliberately not offered: none of the existing file managers uses it (machine code of `cdfm`, `nullfm`, `pcf`, `pipeman`, `pkman`, `rbf`, `scf`, `spf`), see section 5. To be checked again once a file manager uses it
9. ~~`Q$GetStt` with the path option code on `/t1` returns `QErr$Param`~~ – settled, see section 5 (`SS_PATHOPT`): the code is 0 and the block is as assumed; SCF needs a buffer of at least 0x1A2 bytes, only 1 … 128 had been tried. rbf's `0xB2` is `E_BUF2SMALL`: rbf needs at least 88 bytes
10. ~~`Q9_DevList.cur_process`~~ – as with the existing IOMan: every attach (also the one in `Q$Open`) enters the caller before the attach entry of the file manager runs; every detach (also the one in `Q$Close`) sets 0; read and write leave the field alone (`q9iol`, `q9iol t<n>`: 2 → attach 3 → detach 0 → open 3 → close 0)
11. ~~Services for system state only~~ – two service tables as with the existing IOMan, plus `Q$TranPN`, `Q$CIOProc`, `Q$SGetSt` and `Q$IODel`, see section 2
12. ~~Buffer check~~ – as with the existing IOMan: for a caller in user state the IOMan calls `Q$ChkMem` (6) before the file manager for the data buffer of `Q$Read`/`Q$ReadLn` (mode 3) and `Q$Write`/`Q$WritLn` (mode 1) with the byte count; in system state it does not check. Status parameters are checked by the file manager itself: with `Q9_PD_SYSTATE` clear, SCF fetches the process (`Q$FindPD`) for `Q$GetStt`/`Q$SetStt` `SS_PATHOPT` and checks the option buffer with its own size (0x1A4 and 0x1A2). The sequence of kernel services for `q9iot` is the same as with the existing IOMan (trace). The kernel checks ranges with `Q$ChkMem` against the memory of the process (own memory, modules for reading, data modules for writing): a buffer in the kernel or a read buffer in module code is refused with `QErr$BPAddr` (0xD2), the same with both IOMans (`q9iomp`). Deviation: our IOMan also checks the buffer of `Q$CIOProc`, the existing one does not (it overwrites a buffer in module code)
13. ~~Alias list and configuration~~ – `Q$Alias`, `Q$RdAlst` and `Q$Config` as with the existing IOMan, see section 2
