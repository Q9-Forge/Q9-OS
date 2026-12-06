# kernel_common

German version: [README_de.md](README_de.md)

CPU-independent kernel building blocks shared by `kernel_68k`, `kernel_x86` and `kernel_arm64`.
All sources are plain C89/C11 with fixed-width types (`uint8_t`, `uint16_t`, `uint32_t`, `size_t`)
and byte-wise memory access, so they compile and run identically on big-endian 68k and
little-endian x86/ARM64 targets as well as on 64-bit host test builds.

## Naming Convention

All files, macros and functions in this directory use the `q9k_` / `Q9K_` prefix:

- `q9k_base.h`: fixed-width types (with `Q9K_NO_STDINT` fallback for compilers without `<stdint.h>`),
  linkage mode macros (`Q9K_API`, `Q9K_PRIVATE`) and boolean constants (`Q9K_FALSE`, `Q9K_TRUE`).
- `q9k_endian.h` / `q9k_endian.c`: alignment- and byte-order-independent 16- and 32-bit
  big-endian and little-endian readers and writers (`q9k_read_u16_be`, `q9k_read_u16_le`,
  `q9k_read_u32_be`, `q9k_read_u32_le`, `q9k_write_u16_be`, `q9k_write_u16_le`,
  `q9k_write_u32_be`, `q9k_write_u32_le`).
- `q9k_modcheck.h` / `q9k_modcheck.c`: Q9-System module integrity primitives:
  - 24-bit module CRC (polynomial `0x800063`, start `0xFFFFFF`, valid residue `0x800FE3`):
    `q9k_crc24_update`, `q9k_crc24_check`, `q9k_crc24_check_word`, `q9k_crc24_store`,
    `q9k_crc24_store_word`.
  - 16-bit header parity (XOR of all header words equals `0xFFFF`):
    `q9k_header_parity_ok_be16`, `q9k_header_parity_ok_le16`,
    `q9k_header_parity_set_be16`, `q9k_header_parity_set_le16`.

## Linkage Modes and Kernel Integration

The three Q9-OS kernels use very different toolchains and build styles. `q9k_base.h` supports
both models from a single implementation without duplicating code:

1. **External linkage (default):**
   Each `q9k_*.c` file is compiled once and linked with the kernel.
   - `kernel_68k`: `build.sh` copies `q9k_*.h` and `q9k_*.c` into its build directory, passes
     `-dQ9K_NO_STDINT` to the 68k cross compiler and links `q9k_endian` and `q9k_modcheck` at
     the end of `CFILES`. `q9m68k_modcheck.c` and `q9m68k_moddir.c` delegate endian reads,
     module CRC and big-endian header parity to `kernel_common`.
2. **Header-only mode (`Q9K_HEADER_ONLY`):**
   Defining `Q9K_HEADER_ONLY` before including a `q9k_*.h` header turns every `q9k_` function
   into `static inline` and pulls in the matching `q9k_*.c` implementation.
   - `kernel_68k` host tests (`tests/run_hosttests.sh`): pass `-DQ9K_HEADER_ONLY` and
     `-I../kernel_common` so every single-file host test compiles without extra link inputs.
   - `kernel_x86`: `q9x86_module.c`, `q9x86_modfix.c`, `q9x86_info.c` and `q9x86_load.c`
     include `../kernel_common/q9k_*.h` with `Q9K_HEADER_ONLY`. This also keeps external
     consumers of `q9x86_module.c` (such as `ioman_x86` and `kernel_arm64` host tests) working
     without extra include flags.
   - `kernel_arm64`: `module_bytes.h` and `module_format.h` include `../kernel_common/q9k_*.h`
     with `Q9K_HEADER_ONLY`, fitting cleanly into the header-based ARM64 unity build and all
     standalone host/QEMU tests.

## Running Host Tests

```sh
sh kernel/kernel_common/tests/run_tests.sh
```

The test script compiles and runs `tests/test_q9k_modcheck.c` with `-Wall -Wextra -Werror -pedantic`
in six configurations: C89 and C11, each with external linkage, `Q9K_HEADER_ONLY`, and
`Q9K_NO_STDINT`.
