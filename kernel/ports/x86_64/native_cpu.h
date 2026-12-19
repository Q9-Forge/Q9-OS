#pragma once
#define Q9A_RUNTIME_ARCH "x86-64"
/* EB 16 jumps over the native 24-byte prefix. Pad to a 32-bit signature. */
#define Q9_NATIVE_BRANCH 0x909016ebU
#define Q9_NATIVE_SECONDARY_BIAS 0
/* SysV CALL places a return address below a 16-byte aligned frame. */
#define Q9_NATIVE_STACK_RETURN 1
/* RIP-relative drivers keep their code and writable statics contiguous. */
#define Q9_NATIVE_PRIVATE_DRIVER_IMAGE 1
#define Q9_NATIVE_PRIVATE_PROGRAM_IMAGE 1
