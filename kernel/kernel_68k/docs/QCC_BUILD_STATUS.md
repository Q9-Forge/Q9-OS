# Building the 68k kernel with QCC (status)

German version: [QCC_BUILD_STATUS_de.md](QCC_BUILD_STATUS_de.md)

As of 2026-12-01. Goal: the kernel builds with the QCC chain through qmake like the managers and
drivers, and the foreign tool chain leaves `build.sh` (item 1 of
[REFERENCE_BLOCKLIST.md](REFERENCE_BLOCKLIST.md)).

## Probe

`tools/qcc_probe.sh` runs every kernel C file through `qcpp`, `qcir`, `qir68k -native -part`,
`qo68k` and `qr68k`, and assembles `q9m68k_entry.a` and the test modules with `qr68k`. There is no
link step yet.

| QCC build | C files | `q9m68k_entry.a` | Test modules |
|---|---|---|---|
| SDK `DEVTOOLS/MACOS_ARM64/BIN` (2026-11-11) | 21 of 35 | ok | 28 of 28 |
| Q9-QCC `main`, local builds (2026-11-30) | 26 of 35 | ok | 28 of 28 |
| Q9-QCC branch `fix/qcir-kernel-constructs` (`bde3d87`, not yet in `main`), local builds (2026-12-01) | 35 of 35 | ok | 28 of 28 |

The gaps Q1 to Q7 below were found with the builds of 2026-11-30. With the branch of 2026-12-01
every file passes the probe; whether the generated code is correct only the full regression of a
linked QCC kernel shows (step 3 below).

The SDK tools are behind the compiler repository: the newer builds already handle repeated
`extern` prototypes and hex or suffixed `case` labels. Note: the newer `qir68k` names the option
`-native` (was `-os9`); `manager/*/build.sh` still pass `-os9`.

## Requests for Q9-QCC

Each reproducer is a complete file; `qcir` fails on it with the 2026-11-30 builds.

| # | Construct | Reproducer | Message | Kernel files |
|---|---|---|---|---|
| Q1 | Parenthesized variable before `*` or `-` is read as a cast | `unsigned long f(unsigned long s) { return (s) * 32UL; }` (also `(s) - 8UL`) | `unknown type name 's'` | event, icpt, sysmem (address macros `(base + (i) * size)`) |
| Q2 | `sizeof` of an expression | `struct S { char n[8]; }; int f(struct S *p) { return sizeof(p->n); }`, `sizeof(b[0])`, `sizeof x` | `unknown function 'sizeof'` | ringbuf, exctable, dbg |
| Q3 | Array typedef | `typedef char Chk[4]; int f(void) { return 0; }` | silent `FAIL` | alarm, dbg (compile-time size checks) |
| Q4 | `extern` array declaration | `extern unsigned long T[]; int f(void) { return 0; }` (also `T[4]`) | silent `FAIL` | cinit |
| Q5 | Array size in parentheses in a structure field | `struct S { char a[(2 + 3)]; }; int f(void) { return 0; }` | silent `FAIL` | dbg |
| Q6 | Initializer list over several lines | `static const unsigned short T[] = {` newline `2,` newline `5` newline `}; int f(int i) { return T[i]; }` | `bad or oversized array initializer` | exctable |
| Q7 | String initializer of a static local array | `int f(int i) { static const unsigned char m[] = "abc"; return m[i]; }` | `static local array initializers are not supported` | iopath (Q9-QCC KNOWN_BUGS #5 covers only number lists) |

Also relevant: Q9-QCC KNOWN_BUGS #4 (a `U`/`UL` suffix leaves the type `int`; `-1 < 0U` gives 1).
The kernel uses unsigned constants and comparisons everywhere, so a QCC kernel can compile and
still compute wrong values. The full regression must pass before the QCC kernel replaces the
current one.

Apart from the parts hit by Q1 to Q7, every function and declaration of the 9 files passes
`qcir`; further problems may still show up in the backend and in the link.

## Next steps

1. Q9-QCC fixes Q1 to Q7 (and KNOWN_BUGS #4) and publishes the tools into the SDK.
2. Kernel: QCC build script (C parts with `-native -part`, entry with `qr68k`, link with `ql68k`)
   and a `q9makefile` (all/test/clean calling the script); `kernel` into the `SUBDIRS` of the
   repository root.
3. Full regression with the QCC kernel (`tools/kernel_regress.sh`).
4. Remove the foreign tool chain from `build.sh`; item 1 of the blocklist is done.
