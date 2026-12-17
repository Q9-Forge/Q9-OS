# Blocklist: remaining external references in kernel_68k

German version: [REFERENCE_BLOCKLIST_de.md](REFERENCE_BLOCKLIST_de.md)

As of 2026-12-17.

Code, comments and documentation of the 68k kernel speak of the Q9 system only. The places below
still name an outside product, tool or vendor module. They are not plain wording: each is a real
dependency of the build or of the tests, or a value other modules may rely on. They stay until the
replacement listed in the last column exists; new references must not be added.

| # | What | Where | Why it stays | Replacement |
|---|---|---|---|---|
| 1 | Foreign tool chain (C compiler, assembler `r68`, linker `l68`, build driver, under Wine); variable `MWOS`, `os9-toolchain.sh`, `wineprefix-os9` | `build.sh` (`Q9M_TOOLCHAIN=mw`), `README*.md` (table of variables) | Since 2026-12-17 only as the second tool chain: the default build of the image uses QCC (`Q9M_TOOLCHAIN=qcc`, [QCC build status](QCC_BUILD_STATUS.md)); `mw` still gives the link map and `Q9M_SRCDEBUG` | Map output in `ql68k`, then remove `mw` |
| 2 | Disk image tool `os9` (variable `OS9`: `format`, `makdir`, `copy`, `attr`, `gen`) | `tools/*_test.sh`, `tools/mkbootfile.sh`, `README*.md` | The tests build their disk images with it | Own image tool (`tools/image`), then variable `Q9_IMGTOOL` |
| 3 | Prepared boot file and vendor modules: `REFBOOT` (`OS9Boot.noprot.test`), `vendor_*.mod` (`tools/extract_refmods.py`), commands from the tool chain installation (`OS9/68000/CMDS`: `math`, `csl`, `mshell`, `echo` …) | `tools/*_test.sh`, `tools/boot_modules_68k.conf`, `tools/kernel_regress.sh`, `README*.md` | The regression needs a working init module, managers, drivers and shell | Own modules as they become available (init, I/O manager, RBF/SCF, drivers, shell) |
| 4 | Test extension module `os9p2` | `tests/modules/os9p2.a`, `build.sh`, `install.sh`, `tools/login_shell_test.sh`, `q9m68k_entry.a` (test services `$72`/`$73`), test modules `p2test`, `uaccttest`, `iomvtest`, docs | The extension list of the init module in use names this module; the name must match | Rename (e.g. `q9p2`) together with an own init module |
| 5 | Guard long of the system stack `$4A696D69` ("Jimi") | `q9m68k_config.h` (`Q9M_SYSSTK_GUARD`) | Value taken over for compatibility; it is not known yet whether outside tools test it | Decide: keep for compatibility or own value |
| 6 | Text of the stack size warning, `kernel: Warning - proc desc stack size [Init] too small, ignored` | `q9m68k_entry.a` (`Q9M_DiagSysStkText`) | Same wording as the other system | Own wording (changes the kernel binary: separate change with full regression) |

Not listed: the English word "original" in the sense of "the value before" (e.g. "restore the
original stdin") and the generic words "reference count" / "dereference".
