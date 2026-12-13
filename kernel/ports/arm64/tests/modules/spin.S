#include "../../../../native/execution_profile.h"
/* Pure CPU-bound context test: no system calls in the healthy path. */
.section .text.start, "ax"
.global q9a_program_entry
q9a_program_entry:
    b q9a_native_entry
    .long 0
    .quad Q9A_PROFILE_MAGIC
    .quad Q9A_EXECUTION_ABI
q9a_native_entry:
    mov x0, #256
    mov x1, #257
    mov x2, #258
    mov x3, #259
    mov x4, #260
    mov x5, #261
    mov x6, #262
    mov x7, #263
    mov x8, #264
    mov x9, #0
    mov x10, #0
    mov x11, #267
    mov x12, #268
    mov x13, #269
    mov x14, #270
    mov x15, #271
    mov x16, #272
    mov x17, #273
    mov x18, #274
    mov x19, #275
    mov x20, #276
    mov x21, #277
    mov x22, #278
    mov x23, #279
    mov x24, #280
    mov x25, #281
    mov x26, #282
    mov x27, #283
    mov x28, #284
    mov x29, #285
    mov x30, #286
spin_loop:
    add x9, x9, #1
    add x10, x10, #1
    cmp x9, x10
    b.ne spin_failed
    cmp x0, #256
    b.ne spin_failed
    cmp x1, #257
    b.ne spin_failed
    cmp x2, #258
    b.ne spin_failed
    cmp x3, #259
    b.ne spin_failed
    cmp x4, #260
    b.ne spin_failed
    cmp x5, #261
    b.ne spin_failed
    cmp x6, #262
    b.ne spin_failed
    cmp x7, #263
    b.ne spin_failed
    cmp x8, #264
    b.ne spin_failed
    cmp x11, #267
    b.ne spin_failed
    cmp x12, #268
    b.ne spin_failed
    cmp x13, #269
    b.ne spin_failed
    cmp x14, #270
    b.ne spin_failed
    cmp x15, #271
    b.ne spin_failed
    cmp x16, #272
    b.ne spin_failed
    cmp x17, #273
    b.ne spin_failed
    cmp x18, #274
    b.ne spin_failed
    cmp x19, #275
    b.ne spin_failed
    cmp x20, #276
    b.ne spin_failed
    cmp x21, #277
    b.ne spin_failed
    cmp x22, #278
    b.ne spin_failed
    cmp x23, #279
    b.ne spin_failed
    cmp x24, #280
    b.ne spin_failed
    cmp x25, #281
    b.ne spin_failed
    cmp x26, #282
    b.ne spin_failed
    cmp x27, #283
    b.ne spin_failed
    cmp x28, #284
    b.ne spin_failed
    cmp x29, #285
    b.ne spin_failed
    cmp x30, #286
    b.ne spin_failed
    b spin_loop
spin_failed:
    mov x0, #99
    mov x8, #17
    svc #0
    b spin_failed
