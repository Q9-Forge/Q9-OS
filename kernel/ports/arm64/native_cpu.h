/* Native program entry and saved register conventions for ARM64. */
#pragma once
#define Q9A_RUNTIME_ARCH "ARM64"
#define Q9_NATIVE_BRANCH 0x14000006U
#define Q9_NATIVE_SECONDARY_BIAS 0
#define Q9_NATIVE_VERSION "Q9 ARM64 0.2 - EL0 shell and command modules"
/* ARM forbids privileged instruction fetch from EL0-writable pages.
 * Use a portion of the existing privileged kernel BSS reservation. */
#define Q9_NATIVE_IO_CODE_BYTES (1024U * 1024U)
