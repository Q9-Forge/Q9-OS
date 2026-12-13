# Portable OS-9 module container

The ARM64 builder and loader use the 88-byte portable OS-9 common header
shown in Microware's OS-9 2.2 Technical Manual. All scalar header fields in
this Q9 profile are little-endian. Header-relative offsets remain 32 bits;
they do not become 64-bit host pointers when the processor is AArch64.

| Offset | Bytes | Microware field | Current use |
|---|---:|---|---|
| 0x00 | 2 | m_sync | 0xff79 (bytes 79 FF) |
| 0x02 | 2 | m_sysrev | 2, portable Q9 profile |
| 0x04 | 4 | m_size | Total file size, including CRC trailer |
| 0x08 | 4 | m_owner | Group/user, currently zero |
| 0x0c | 4 | m_name | Offset to NUL-terminated module name |
| 0x10 | 2 | m_access | Access permission bits |
| 0x12 | 2 | m_tylan | Type in high byte; language in low byte |
| 0x14 | 2 | m_attrev | Attributes in high byte; revision in low byte |
| 0x16 | 2 | m_edit | Edition |
| 0x18 | 4 | m_needs | Zero; no CRC stored here |
| 0x1c | 4 | m_share | Zero; no kernel load address stored here |
| 0x20 | 4 | m_symbol | Zero |
| 0x24 | 4 | m_exec | Entry offset; init uses it to locate its configuration table |
| 0x28 | 4 | m_excpt | Zero |
| 0x2c | 4 | m_data | Total private initialized data and BSS required |
| 0x30 | 4 | m_stack | Stack requirement |
| 0x34 | 4 | m_idata | Offset to initialized-data prefix and bytes (programs) |
| 0x38 | 4 | m_idref | Offset to code/data pointer lists (programs) |
| 0x3c | 4 | m_init | Zero |
| 0x40 | 4 | m_term | Zero |
| 0x44 | 4 | m_dbias | Private-data base bias; zero for ARM64 system modules |
| 0x48 | 4 | m_cbias | Second RV64 private-data base bias; zero otherwise |
| 0x4c | 2 | m_ident | Zero |
| 0x4e | 8 | m_spare | Zero |
| 0x56 | 2 | m_parity | Complemented XOR of preceding header words |

Type/language and attribute/revision are 16-bit numbers. For example, a
program/object module has m_tylan 0x0101. System/object is 0x0c01; reentrant
and system-state attributes produce m_attrev 0xa000 with revision zero.
The header XOR, including parity, must be 0xffff.

The body is followed by alignment padding and a four-byte trailer: zero,
then three CRC bytes, most significant CRC byte first. CRC-24 uses polynomial
0x800063, initial value 0xffffff, and final complement 0xffffff. It covers
all bytes through the zero preceding the CRC. A raw CRC over the complete
module must give 0x800fe3. The check value for ASCII `123456789` is 0x200fa5.
Module size includes the entire trailer. Files remain 16-byte aligned. Private data is allocated separately at fork;
its size and initialization are described by the header tables.

[`module_format.py`](../../../tools/q9build/module_format.py) seals headers and trailers. [`module_format.h`](../../core/module_format.h) validates
them in both the loader and kernel. The existing x86 header decoder and
module-directory implementation are reused without changing their format
or behavior. ARM64 adds its own CRC and profile validation.

The kernel's fixed load address and Q9 AArch64 execution tag (0xa647) now
live in the boot bundle's separate kernel profile. Each boot-module table
entry contains start, end and ABI tag. These are Q9 boot metadata, not
Microware header fields. External program files additionally carry a native
execution prefix at m_exec: a branch over one zero word, an eight-byte
`Q9A64ABI` marker and an eight-byte ABI value. The branch target is m_exec+24.
The marker/tag are checked for boot and disk programs and covered by the module
CRC. A valid common container alone does not identify its instruction set.
No common-header field is repurposed for this prefix.

## References and compatibility boundary

- [Microware OS-9 2.2: Module Header Definitions](https://manualzz.com/doc/o/p47as/microware-2.2-os-9-operating-system-technical-manual-module-header-definitions)
  defines the portable common fields, including m_dbias and m_cbias, and
  complemented XOR parity.
- [Microware OS-9 2.2: F_CRC](https://manualzz.com/doc/o/p47f2/microware-2.2-os-9-operating-system-technical-manual-f_crc)
  describes the complemented 24-bit CRC, zero byte, four-byte field and
  full-module residue.
- [Microware OS-9 2.2: The CRC Value](https://manualzz.com/doc/o/p47aq/microware-2.2-os-9-operating-system-technical-manual-the-crc-value)
  specifies coverage of the header and body and inclusion in module size.

This matches the documented common-header layout and CRC-24 convention.
A real ARMv7 module was subsequently obtained from the public
[XiSys OS-9 ARMv7 evaluation package](https://www.xisys.de/download/Demo/XiOS9armv7.zip),
linked by the [vendor download page](https://www.xisys.de/en/downloads/).
The `install` member is 50,728 bytes and uses sync **0xff79**, revision 2,
the same common-field offsets and parity at 0x56. Its XOR over the first
88 bytes is 0xffff. Its trailer is `00 81 dc 42`; CRC-24 over the whole
module gives 0x800fe3. This independently confirms our parity and CRC rules.

Q9 ARM64 uses sync 0xff79 to match this verified ARM container. The former
portable/x86 sync 0x4afc is rejected by the ARM64 loader. The sample contains ARM32 instructions, not
AArch64 instructions; it does not establish a Microware ARM64 sync or ABI.
The reference archive and extracted module are retained under ignored
`build/reference/`, with a JSON report of decoded fields and SHA-256 hashes.
The module SHA-256 is
`3b71bb051a9b9bb1458e76faa0af63d6e5b7f82dec5ec3a14736736a534d0e6a`.
No vendor binary is included in the source tree or boot image.
The old 0xa641 revision and payload-only CRC32 format are rejected.

Q9 RV64 uses its own sync **0x5652** (bytes `52 56`, “RV”), with the same
revision-2 common-header layout, parity, and CRC. This lets `ident` and the
kernel distinguish RV64 modules from ARM modules without changing ARM64's
verified container marker.

This is container-format work. The init payload, supervisor ticker interface,
private process images and system-call ABI remain Q9-specific. ARM32 machine
code cannot execute as AArch64, and a genuine Microware ARM module is not
claimed to be loadable or executable by this kernel.

Verification: build first, then run `python3 tests/module_format_test.py`.
It checks fixed CRC vectors, C validation and agreement with the independent
Q9-Tools module encoder for every emitted module. The QEMU console and boot
validation suites cover execution, byte dumps, metadata, corrupted headers,
CRC trailers and boot profile rejection.

Program `m_idata`/`m_idref` now use portable table/grouping conventions with
native 8-byte pointer words. The packager converts data-target ADRP instructions
to x28-relative ADDs, allowing one immutable code image to serve different
private data bases. This execution model requires ABI 0xa647; it does not imply
ARM32 binary compatibility. See `process_data.h`, `shared_module.py`, and ABI.md
for the supported profile and rejection rules.

## ARM64 compiler and packager contract

This document defines the module tables together with ABI.md, which defines the
ARM64 process ABI and x28 private-data base. Changes to either contract require
coordinated loader, linker and packager changes and mixed QCC/Clang tests.

Compile all objects with hidden visibility (`-fvisibility=hidden`); external data
and address-taken function declarations must also have hidden visibility. GOT-based
code references are rejected rather than left pointing at unrelocated addresses.
`build_shared` supports `R_AARCH64_LDST128_ABS_LO12_NC` (299) for immutable SIMD
constants and private data, including its x28-relative ADRP conversion. Private data
is limited to 16 MiB; successful allocation also depends on available RAM.

The kernel retains FP/SIMD state across exceptions, scheduling and debugger stops.
Kernel code remains compiled with `-mgeneral-regs-only`; EL0 code may use FP/SIMD.
