# Q9 kernel for x86

German version: [README_de.md](README_de.md)

Kernel of the Q9-System for 32-bit x86 (80386 protected mode). It boots in
QEMU, finds modules in boot memory, starts processes from them in user and
in system state and serves system calls through `INT 0xFF`. Existing x86
programs and system modules for the Q9 interface run unchanged: I/O
manager, file and network managers, drivers, shell and graphical user
interface.

## Status

| Area | Status |
|---|---|
| Boot | Q9Boot Multiboot 1 stage loads the validated `kernel` module and module bundle; flat GDT with TSS, IDT with 256 vectors |
| Platform | Required `platform` system module supplies 8259 PIC and 8254 PIT operations |
| Interrupts | 8259 PIC on `0x40`–`0x4F`, 8254 PIT as clock, routine lists for `Q$Irq` |
| Console | COM1 in the kernel; keyboard/VGA too with system modules |
| Memory | arena with 16-byte granularity, free list sorted by address |
| Modules | header check (sync, parity, CRC), relocation, module directory with subdirectories |
| Processes | process table from the init module, scheduler with aging, minimum priority, time slices, threads |
| States | modules with the supervisor attribute run in ring 0, all others in ring 3 with their own kernel stack (16 KiB) |
| Services | all services of the Q9 service table (75 in user state) except 82, 91, 92; see `q9k_svcnum.h` |
| Debugger | `Q$Dfork`, `Q$Dforkm`, `Q$Dexec`, `Q$Dexit`, `Q$Dattach` with single step and breakpoints |
| Faults | exceptions go to the routines of the process (`Q$Strap`) or end it; a fault in the kernel leads to a panic with a register dump |

## Names

The numbers of services and errors are fixed by the Q9 interface so that
existing programs run. The names are those of the Q9-System:

| Kind | in text | in code | Example |
|---|---|---|---|
| Kernel service | `Q$Name` | `Q9_SVC_NAME` | `Q$Link` = `Q9_SVC_LINK` = 32 |
| I/O service | `Q$Name` | `Q9_IO_NAME` | `Q$Open` = `Q9_IO_OPEN` = 159 |
| Error | `QErr$Name` | `Q9_ERR_NAME` | `QErr$MNF` = `Q9_ERR_MNF` = `0xDD` |
| Signal | `QSig$Name` | `Q9X_SIG_NAME` | `QSig$Wake` = 1 |

## Layout

The x86 port sources and tests are in this directory. The shared 32-bit C core is in `../kernel_common/`.

- **Shared 32-bit kernel:** `kernel_common/q9k_*` owns coldstart, boot handoff,
  process/task lifecycle, traps and services, debugger, module loading, and the
  kernel managers used by x86 and ESP32. Both build scripts compile these exact
  source files; the x86 build compiles the shared files directly.
- **x86 specific:** `q9x86_entry.S` (boot and embedded kernel-module header), `platform.S` (PIC/PIT platform module), `q9x86_isr.S` (interrupt stubs),
  `port/q9_port_frame.h` (saved-register layout), `q9x86_gdt`,
  `q9x86_trap_init` (IDT), `q9x86_platform` (module binding), `boot/multiboot.c`,
  `q9x86_console` and `q9x86_native.S` (Q9 module register calls).
- **Kernel services:** the shared implementations include `q9k_svc` (services),
  `q9k_task` (processes, switching, signals, waiting), events, semaphores,
  locks, alarms, information services, module directory, file loading, debugger,
  system-module startup and coldstart.
- **Test modules:** `tests/modules/*.S`, hand-written position-independent
  modules; `q9x86_modfix` fills in size and header parity.
- **Host tool:** `q9x86_modcheck <module file>...` checks header and
  relocation of any module files.

## Building and testing

Requirements: `clang` (target `i386-unknown-none-elf`), `ld.lld`,
`qemu-system-i386`. On macOS the build selects Clang through `xcrun`, so
a target-only compiler elsewhere on `PATH` does not override Xcode. Set
`Q9X_CC` explicitly to use another cross compiler.

```sh
cd kernel/kernel_x86
sh tests/build_host_tests.sh   # host test suites (sources in tests/)
sh run_qemu_test.sh            # builds kernel and boot file, boots in QEMU, checks the log
```

`build.sh` knows the variants `Q9X_VARIANT=test` (default, with self test
and automatic QEMU exit) and `Q9X_VARIANT=release`. By hand:

```sh
qemu-system-i386 -kernel build/q9kernel.elf -initrd build/bootfile -serial stdio -display none
```

The QEMU test covers: vector stubs, arena, clock, process switching,
ring 3 and ring 0, protection fault, exceptions, waiting for children,
signals with intercept routine, system modules with their own services,
system globals, blocking in system state, events and usemaphores, time,
names, libraries, information services, alarms, `Q$Chain`, CRC, exception
routines, data modules, semaphores, priorities, trap handlers, module
directory subdirectories, threads, process control (`Q$Sspd`, `Q$Aproc`,
signal queue), remaining time of `Q$Sleep`, the debugger interface (test
module `q9dbgt`) and a memory leak check. The host test of the scheduler
checks the minimum priority.

### With existing x86 modules

`run_qemu_orig.sh` appends existing x86 modules (not in the repository) to
the boot file and builds with `Q9X_TRACE`, which reports every failing
service call. The modules are taken from `Q9X_ORIG_DIR`; a name with `/`
is used as a path.

```sh
Q9X_ORIG_DIR=/path/to/the/modules Q9X_PARAMS='shell' \
    sh run_qemu_orig.sh q9io ioman scf <driver> <descriptor> shell <library>
```

Environment variables:

| Variable | Meaning |
|---|---|
| `Q9X_PARAMS` | parameter line of the first process |
| `Q9X_INPUT`, `Q9X_INPUT_DELAY`, `Q9X_INPUT_FILE`, `Q9X_INPUT_PACE` | input through COM1 (`\r` = end of line, `\033` = end of file) |
| `Q9X_KEYS` | input through the PC keyboard (QEMU monitor) |
| `Q9X_BOOT=orig` | boot file only from the given modules, an init module of its own among them |
| `Q9X_CONSOLE`, `Q9X_INIT_PARAMS` | change console and start line of that init module (work copy only) |
| `Q9X_DISK` | disk image as first IDE disk (snapshot, never changed) |
| `Q9X_NIC`, `Q9X_HOSTFWD`, `Q9X_GUEST_ADDR` | network card, port forwarding from the host |
| `Q9X_QEMU_MEM`, `Q9X_QEMU_TIMEOUT` | memory (MiB), watchdog (s) |
| `Q9X_MONITOR_SCRIPT` | timed QEMU monitor commands (`wait N`, `mouse_move`, `screendump`) |
| `Q9X_QEMU_DEBUG` | QEMU log to `$Q9X_WORK/qemu.log` |
| `Q9X_TRACE_PROC` | log every service call of one process |
| `Q9X_WORK` | work directory (default `/tmp/q9x86-orig`) |

When the watchdog ends QEMU, registers and stack are in `registers.txt` and
the screen is in `screen.ppm` in the work directory.

Checked locally with existing x86 modules: boot from a disk image with
shell and startup file, file system on disk and RAM disk, output
redirection and pipes, network (`ping`, Telnet and FTP access from
outside), graphical user interface with start menu, terminal window and
file manager, and the utilities that stop processes (`Q$Sspd`) and call
the system debugger (`Q$Sysdbg`).

## Rules of the Q9 interface (x86)

- **System call:** `EAX` (and mostly `ECX` too) points to a parameter
  block, then `INT 0xFF`. Block header: function code (16 bits), edition
  (16 bits), error code at +4, block size at +8, parameters from +12. The
  blocks are packed to 2 bytes.
- **Dispatcher:** separate tables for callers in user and in system state,
  16 bytes per entry (routine, data, reserved, edition from/to). Unknown
  code: `QErr$UnkSvc` (`0xD0`), edition out of range: `QErr$Param`
  (`0xE1`). System modules register their own services with `Q$Ssvc` and
  are called in their register convention (`EAX` = block, `EBX` = data,
  descriptor and register frame on the stack).
- **Process start:** memory of data area, stack, parameter copy and a
  32-byte start block at the top. `EAX` points to the start block, `EBX`
  to the data (with bias), `ESP` to the parameters, all other registers 0.
  A process ends with `Q$Exit`.
- **Selectors:** system state `0x20`/`0x38`, user state `0x2B`/`0x33`; in
  system state `FS:[0]` gives the system globals (`0x1B60` bytes, service
  entry at `+0xA8C`).
- **Register frame:** `0x40` bytes (segment registers, `EDI`…`EAX` with
  `CR0` in the place of `ESP`, vector, `EIP`, `CS`, flags, `ESP`, `SS`);
  offsets in `q9k_frame.h`.
- **Init module:** system module `init`; its execution offset points to
  the configuration record (number of processes, event table, clock, time
  slice, priorities, minimum priority, maximum age, signal queue, start
  modules, first process).
- **System modules:** started at cold start from the lists of the init
  module (pre-I/O, extensions, I/O manager): `EAX` = system globals, `EBX`
  = data area. At every fork the kernel calls `Q$Iofork`, at every end
  `Q$Ioexit` of the I/O manager.
- **Processes in the Q9 layout:** every process has a descriptor and a
  process data record (`q9k_osproc.h`); system modules see only these,
  through the process table (globals `+0x7C`), the current process
  (`+0x80`), `Q$Findpd` and as argument of their service routines.
- **Waiting and waking:** the wake signal and `Q$Aproc` take a process out
  of any wait (sleep, `Q$Wait`, event, semaphore, suspended); if it is
  running, a flag stays that ends the next sleep or event wait at once.
  `Q$Sleep` reports remaining time and signal. A process in system state is
  not preempted; when a service blocks, it leaves the CPU and its state
  stays on its kernel stack. This also holds for a system-state process
  that calls services through the service entry of the globals, without
  `INT 0xFF` (counted in `Q9X_Process.sys_calls`): a pending switch waits
  until it leaves its outermost service, a kill or signal until it is back
  in its own code (test module `q9nopre`).
- **Signals:** queue per process (size from the init module, `Q$Sigrs`),
  blocked with `Q$Sigmask`, cleared with `Q$Clrsigs`; one slot stays
  reserved for the signals below 32.
- **Scheduler:** aging with a maximum age; processes below the minimum
  priority do not run (except in system state); both can be changed with
  `Q$Setsys`.
- **Module directory:** nodes in the Q9 layout (globals `+0x74`, address
  tree `+0x78`), subdirectories, current and alternative directory per
  process.
- **Events, locks, alarms, semaphores:** records in the Q9 layout (events:
  table at globals `+0x70`, size from the init module).
- **Debugger interface:** a child started with `Q$Dfork` waits in state
  `d` for its debugger; its registers are in the register buffer of the
  debugger (layout of the register frame). `Q$Dexec` lets it run: mode 1
  with INT3 at up to 16 addresses (only while the child runs), modes 2/3
  with single step, breakpoint list and counter. It stops at a breakpoint,
  the end of the counter, an exception, a signal, `Q$Chain`, `Q$Exit` and
  `Q$Fork`. `Q$Dexit` ends it, `Q$Dattach` takes over a running process.

## Provisional or open

The places in the code are marked with `[PROVISIONAL]`.

- **No memory protection in hardware:** ring 3 prevents privileged
  instructions, but without paging every process can read and write all
  memory. `Q$Chkmem` does check ranges, though: a process in user state may
  use its own memory (data and stack, `Q$Srqmem` blocks, library data, the
  stacks of its threads), read every module and write data modules; system
  state may use everything. I/O manager and file managers check the buffers
  a program hands them with it (test module `q9iomp`).
- **Services with interrupts disabled:** interrupt routines run on the
  kernel stack of the interrupted process; alarms are handled directly in
  the clock tick. `Q$Sleep(1)` from system state therefore sleeps one tick
  instead of only giving up the time slice.
- **Threads:** the exit status of a thread that is not detached is not
  kept; the thread table of the process data is not maintained. `Q$Chain`
  fails with `QErr$TState` while other threads are alive.
- **Debugger:** segment registers are not taken from the buffer, threads
  cannot be taken over, processes already debugged are refused; when the
  waiting debugger is woken by a signal, the child stops too.
- **Exceptions in system state:** the exception entry of a module
  (`Q$Strap` for system-state callers) is not served.
- **Partly filled:** system globals and descriptor hold only the fields of
  `q9k_osglob.h` and `q9k_osproc.h`; the static storage field of the
  process data is used as base for trap handlers without memory of their
  own.
- **Details:** `Q$Cmpnam` reports only 1 as difference with wildcards;
  `Q$Load` does not return the unused rest of the block; `Q$Srqmem`
  ignores the memory type; `Q$Retpd` accepts only descriptors from
  `Q$Allprc`; `Q$Nproc` puts a caller that still runs back into the active
  queue; at most 32 module directories, whose permissions are not checked
  when searching.
- **Boot path:** the production x86 image starts with `q9boot.elf`. Q9Boot validates the `kernel` Q9 module and remaining boot modules, provides the usable RAM map, loads the file-backed kernel module at its fixed address, reserves the full kernel span including BSS, then transfers control to the entry that clears BSS. The in-kernel `build.sh` QEMU self-test keeps its direct Multiboot entry for kernel testing.

## Next steps

1. Move common code with the 68k kernel to `kernel/kernel_common`.
2. Try threads and the debugger interface with real users.
3. Paging and memory protection.
4. Boot Q9Boot and the module bundle directly from an x86 disk image.
5. Enable interrupts during services, alarms in the system process.
