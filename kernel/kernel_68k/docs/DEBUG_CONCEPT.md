# Debug concept of the 68k kernel

German version: [DEBUG_CONCEPT_de.md](DEBUG_CONCEPT_de.md)

Goal: errors in the kernel and in the interplay with external modules (I/O manager, file managers,
C library, shell) are **measured**, not guessed. Output that used to be built into throw-away kernel
copies (service call sequence, registers at entry and exit, values at a stack overflow) is provided
as fixed tools that can be switched off.

## 1. Kernel variants

| Variant | Content |
|---|---|
| **development** | all debug measures of this document, test processes and diagnostics |
| **atomic** | the kernel only; no debug code, no test processes, no run-time cost |

One switch in `build.sh` (`Q9M_KERNEL_VARIANT=development|atomic`) controls both languages:

- **C:** `-dQ9M_DEBUG` (in addition to `-dQ9M_KERNEL_DEVELOPMENT`), in the code `#ifdef Q9M_DEBUG`.
- **Assembler:** r68 has no `#ifdef`, but `ifne`/`ifeq` on symbols; `build.sh` sets the symbol from
  outside (`r68 -a=Q9M_DEBUG`), in the code `ifne Q9M_DEBUG` … `endc`.

Test processes and markers, the race ring, the frame check in the timer interrupt, the memory trace
and the scattered trace cells are all under this switch.

## 2. Service call trace

### 2.1 What is recorded

| Event | When | Content |
|---|---|---|
| **entry** | dispatcher, before the handler | callcode, process, user, depth, parameters |
| **return** | dispatcher, after the handler | result (carry, error code), output values |
| **internal entry / return** | macro `Q9M_TRACE_FN` in kernel functions | function id, up to two values |

**Depth:** nested calls (service calls of the I/O manager inside `Q$Load`, loading inside `Q$Fork`,
internal functions) carry their depth and are indented in the display. The configuration call itself
(2.5) is never recorded.

### 2.2 Compact record format

The kernel stores **binary and compact**; only the tool expands and formats. Records of variable
length, big-endian, aligned to 2 bytes (see `q9m68k_trace.h`):

| Offset | Size | Field |
|---|---|---|
| +0 | 1 | record type: 1 entry, 2 return, 3 internal entry, 4 internal return, 5 lost records, 6 process info, 7 time base |
| +1 | 1 | record length in bytes (including the head) |
| +2 | 1 | callcode or function id |
| +3 | 1 | bits 0–3 depth, bit 4 carry (return), bit 5 record truncated |
| +4 | 2 | process id |
| +6 | 4 | tick counter since the boot |
| +10 | 2 | fine time within the tick |
| +12 | n | payload by record type and detail level |

- From **detail level 2** on, entry and return records carry `D0, D1, D2, A0, A1` of the caller
  (inputs or outputs) and, for calls with a name parameter, the name (up to 15 characters; the
  pointer alone would be worthless later; truncation sets bit 5).
- **Time:** every entry and return record carries the full tick counter (100 ticks per second, the
  32-bit counter lasts more than 497 days). A time base record (type 7) relates ticks to date and
  time.
- **User:** a type 6 record is written when a process appears for the first time and at `Q$Fork`.
- **Lost records:** if records are dropped, a type 5 record with their count is inserted.

### 2.3 Filters

All filters act before storing (the buffer stays free for what matters) and can be combined:

| Filter | Form |
|---|---|
| **service calls** | bit mask over all **256** callcodes, each on/off |
| **internal functions** | own bit mask over the function ids |
| **process** | process id, 0 = all |
| **user** | group.user, 0 = all |
| **path** | process local path number (from `D0.w` of the I/O calls) |
| **file** | file id (device + sector of the file descriptor); not implemented yet |
| **errors only** | only returns with carry set |
| **detail level** | 1: code/process/result, 2: + registers and name, 3: + internal functions |

### 2.4 Configuration call `Q$Q9Dbg` (`$7F`)

One callcode with sub functions. `$7F` lies far away from the standard service codes (they end
below `$71`; the I/O calls start at `$80`).

| `D0.w` | Sub function | Input |
|---|---|---|
| 0 | version/capabilities | – (output: version, buffer size, record count) |
| 1 | trace on/off | `D1` = 0/1 |
| 2 | set the service call mask | `A0` = 32-byte mask |
| 3 | read the service call mask | `A0` = target, 32 bytes |
| 4 | set a filter | `D1` = filter kind, `D2` = value |
| 5 | set detail level/mode | `D1` = level, `D2` = output buffer/console/both, overwrite/halt |
| 6 | read a ring buffer | `D3` = buffer number (trace = 0), `D1` = from record, `D2` = max. bytes, `A0` = target (output: bytes read, next record, lost records) |
| 7 | clear a ring buffer | `D3` = buffer number |
| 8 | set the internal function mask | `A0` = mask |

In the **atomic** kernel the callcode is not registered (unknown service error). The C header
`q9m68k_dbg.h` holds the interface of the kernel side.

### 2.5 Output

- **Ring buffer** (default): compact, hardly changes the timing.
- **Console** (switchable, also both): one short line per record directly on the UART; visible at
  once, but mixed with program output and slower.
- **Reading** through `Q$Q9Dbg` sub function 6. The emulator can also read the buffer directly from
  memory, even after a crash.

### 2.6 Tools

- **`trace`** (program, `tests/modules/trace.a`, plain assembler so it also runs when the C run-time
  is the problem): `trace on|off|clear|show`, `trace mask +Q$Open -Q$SRqMem`, `trace filter pid=7`,
  `trace filter user=0.5`, `trace filter path=3`, `trace filter error=on`, `trace filter detail=3`.
  Showing switches the trace off first (reading writes through `Q$WritLn` itself). Also runs from a
  `startup` file.
- **Host decoder** `tools/q9trace_decode.py <dump>`: decodes the buffer from an emulator dump or a raw
  binary dump. By default entry and return of one call form one line with name, recognized
  parameters, result and duration; `--events` shows them separately, `--regs` adds the raw registers.
  Filters: `--last N`, `--pid P`, `--code +Q$Open -Q$ID`, `--err`, `--name TEXT`.
- **Regression:** `tools/q9dbg_version_probe_test.sh` checks sub function 0, the trace probe and a
  detail level 2 record (`Q$PrsNam` with `A0` and the name `ioman`) in the emulator; the host tests
  `test_q9m68k_dbg.c` and `test_q9m68k_dbg_live.c` check record format, ring buffer and filters.

### 2.7 Ring buffer as a general component

The trace buffer is the first of several ring buffers; later ones may serve as **internal pipes**
(e.g. a system event log read by a program). The ring buffer is therefore an own component
(`q9m68k_ringbuf.c`), the trace its first instance:

| Property | Meaning |
|---|---|
| id | number and name (`0 = trace`) |
| size | in bytes, fixed when created |
| record oriented | records of variable length with a length field; never read half records |
| mode | overwrite (keep the newest) or halt when full (keep the oldest) |
| counters | written records, lost records, read position |

In overwrite mode the read position moves with the dropped records, and a lost marker record stands
at the new read position. Now there is one buffer fixed in the kernel; reading, clearing and mode
already go through the buffer number. Later: buffers created at run time or at boot through the init
module, reading and writing from programs through a small file manager, blocking readers.

## 3. Register preservation check

Development kernel only. At every service call the dispatcher remembers the registers the caller
must get back unchanged (`D2`–`D7`, `A2`–`A6`, minus the documented outputs of the call,
`Q9M_RegChkExempt`) and compares them at the return. A deviation prints
`!R c=<callcode> <reg> <before> <after>` (at most 32 reports). The login test fails on any report.

## 4. Further checks in the development kernel

- **Stack guard per process:** guard values at the low end of the stack block, overflow detection
  (host test `test_q9m68k_firstproc.c`).
- **Memory trace:** every allocation and release as a console line (`M A`, `M F`) and per process end
  the resource line `M R` (module link sum, directory entries, trap slots); `tools/leak_test.sh`
  evaluates them.
- **Regression in one command:** `tools/kernel_regress.sh`.

## 5. Debugger in the emulator

### 5.1 Goals

1. Show every address in trace, dump and debugger **symbolically** (`Q9M_IRQDispatch+$E6`,
   `ioman+$1560`).
2. Breakpoints, single step, registers and memory in the running emulator.
3. **Source debugging:** address ↔ `file.c:line`, breakpoint on a line, single step per line.
4. System views: processes, module directory, paths, trace buffer.

### 5.2 Symbols

- **Kernel:** `l68 -s=<file>` writes `name COD offset` for all global symbols (also assembler labels).
  Run-time address = load address of the kernel (from the boot list) + offset. `static` functions are
  missing in the map and are counted to the preceding symbol.
- **Own modules** (forkchild, trace, later C programs): the build also writes a link map
  (`trace.map`); the output file name stays exactly `trace`, so layout and module relative offsets
  match the loaded module.
- **Modules of other suppliers:** readable link maps (`.map`) or symbol modules (`.stb`) of the tool
  chain, checked against the CRC of the loaded module.
- **Run time mapping:** the emulator reads the module directory from `Q9M_MODDIR_HEAD_ADDR`, checks
  sync word, size and name and maps the PC to the real header address (with A3 or the descriptor as
  hint for private process copies).
- **Source lines:** `<module>.lines` holds the output of
  `q9rof_lines.py --base 0 --module-offset <psect> --format flux`; the emulator adds the module header
  address at run time.

### 5.3 Source debugging

- `xcc -g` passes debug info to compiler and back end and leaves out both optimizers; the code
  becomes larger and different (one statement per code piece), as usual for debug builds.
- The line information is in an own **debug section** of the ROF file, right behind code and
  initialized data. Head: 4 bytes (`$00000106`), then records:
  - **type 2, symbol:** `[00 02][long value][text\0]`, text in stabs style (`int:t1` type,
    `Name:F..` global function with code offset, `name:f..` static function, `year:p7` parameter,
    `a:l7` local, `file.c:SC:<time>` source file). Parameters and locals have an extra byte before
    the value and the distance to A5 as value.
  - **type 1, line:** `[00 01][long code offset][long (line<<12)|column]`.
  - **type 3 / 4:** block start/end with code offset.
  `tools/q9rof_lines.py` reads types 1 and 2 and prints `offset file:line:column`; with `--base` the
  run-time address, with `--module-offset` the code segment offset in the linked kernel, with
  `--symbols` the next function of the link map, with `--end-module-offset` an end mark (`!:0:0`), so
  the line map does not run into uninstrumented run-time code.
- **The whole kernel with `-g` does not work** (about 40 % more code, branches out of range). The
  build switch `Q9M_SRCDEBUG="q9m68k_date.c ..."` compiles only the listed files with `-g`.
- **Far calls:** calls from `q9m68k_entry.a` into C use the register neutral macro `Q9M_FARCALL`
  (PC relative through a label difference the linker resolves); `tools/q9_farcall_check.py` refuses
  every `bsr` to a C function in the build.
- **C compiler QCC:** source lines need the location carried through the whole chain (preprocessor
  line marks, IR, back end, object file); not implemented yet.

### 5.4 Debugger core

- **Monitor in the emulator:** PC breakpoint, watchpoint, single step, register and stack dump.
- **GDB remote serial protocol:** optional stub in the emulator, bound to 127.0.0.1 only
  (`target remote localhost:1234`): registers, memory, software breakpoints, continue, single step,
  vCont, no-ack mode, Ctrl-C. Symbols and source lines were verified live with PCs in private process
  copies of loaded modules.

## 6. Open points

- Fine time: which timer register of the board gives the remaining count and in which unit.
- Function ids for internal calls: one table in the repository, so kernel and tool agree.
- File id filter: the exact status call of the file manager that returns the descriptor sector.
- Description table per callcode from one source for kernel and tool.
- Timing: console output changes the timing a lot; for timing errors use the ring buffer only.
- Test boot (`Q9M_BOOT=test`): the register check reports `D2` changes of `Q$Q9Dbg` (sub functions
  return values in `D2`); `Q9M_RegChkExempt` should list them.
