# Building the 68k kernel with QCC (status)

German version: [QCC_BUILD_STATUS_de.md](QCC_BUILD_STATUS_de.md)

As of 2026-12-17. The kernel and its 28 test modules build with QCC, the default of `./build.sh`.
No Wine and no reference installation are needed. The full regression passes, and the
68k image (`tools/image/68k/mk_full_image.sh`) uses the QCC kernel by default. The reference tool
chain stays available as `Q9M_TOOLCHAIN=mw`.

## Build

`build.sh` uses the same sources, defines and source checks for both tool chains. With `qcc`:

| Part | Tools | Notes |
|---|---|---|
| C files | `qcpp` (`-D_OSK` plus the variant defines), `qcir`, `qir68k -native -part -cpu=<cpu>`, `qo68k`, `qr68k -m<n>` | the first file gets `-runtime` (shared helpers `tc_mul_i32` …); a file without content in the variant is left out (`q9m68k_dbg.c` in the atomic kernel) |
| Entry, test modules | `qr68k` with the `-m` of the reference build, `ql68k` | the 28 test modules are byte-identical to the reference build |
| Runtime stub | `q9m68k_qccrt.a` | `_os_write` for the console output of the runtime part; never called |
| Link | `ql68k q9m68k_entry.r <C objects> q9m68k_qccrt.r -s=q9m68k_debug.map` | no C library, no data area: QCC addresses statics PC-relative; link map in the layout of the reference linker |
| `Q9M_SRCDEBUG` | `qcpp -lines` for the named files, `ql68k -g` | `q9kernel.lines` split into one `<file>.lines` per file, addresses from `Q9M_SYMBOL_BASE` |

Size: about 199 KB (development) and 183 KB (atomic) against 75 KB with the reference compiler.
Calls between the C files therefore need `bsr.l`, and QCC code for the kernel needs a 68020 or
later (`Q9M_QCC_CPU`, default 68030). The C defines still follow `Q9M_CPU_TYPE`.

## Tests (2026-12-17)

| Test | Result |
|---|---|
| `tools/qcc_probe.sh` | 36 of 36 C files, entry and 28 test modules |
| `tools/kernel_regress.sh` with `Q9M_TOOLCHAIN=qcc` | all 21 stages (host tests, login tests of both variants, long and parallel runs with memory balance, interrupt injection with a 1 ms tick, Q$TLink, debugger, semaphores, alarms, own I/O manager, probes) |
| `tools/image/68k/mk_full_image.sh` + `test_full_image.sh` (own CB030 ROM, without `MWOS`) | 10/10, both variants |

## Changes in Q9-QCC that made it possible

- #115: `qir68k -cpu=<cpu>` and `qr68k -m<n>`. From the 68020 on, calls between files are
  `bsr.l` and addresses `(name,pc)`. Neither `ql68k -a` (jump table in the data area) nor
  `-largedata` (calls within one file only) fits a system module of 200 KB.
- #116:
  - Stack arguments of external and signature calls are placed on the stack instead of through
    the static buffer `tc_extcall_tmp`. The buffer was not reentrant, and the kernel is
    preemptive inside service calls.
  - `ql68k` gives a trap library (type 11) the program header with the name after the code
    (`trapfail` made `Q$TLink` hang).
  - `qcc --cpu` for the 68k.
- Before (2026-12-01): the frontend gaps Q1 to Q7 of the first probe (parenthesized variable
  before `*`, `sizeof` of an expression, array typedef, `extern` arrays, parenthesized array size,
  multi-line initializer, string initializer of a static local array) and the `U` suffix
  (KNOWN_BUGS #4).

## Open points

- The reference tool chain (`Q9M_TOOLCHAIN=mw`) is no longer needed by any build or test of the
  kernel; it can be removed from `build.sh` (item 1 of the blocklist).
- A QCC kernel for the 68000/68010 would need far-call veneers in the linker (no `bsr.l` there).
- Code size: QCC code is about 2.6 times the reference build (stack IR, full register save per
  function).
