/* Header for the actual flash-resident kernel image, not a directory placeholder.
 * pack.py seals its size, parity and CRC after linking. */
.section .kernel.header,"a"
.global q9e_kernel_header
q9e_kernel_header:
.short 0x5854,2
.long 0,0,88
.short 0x555,0x0c01,0xa000,1
.long 0,0,0,__kernel_entry_offset,0,__kernel_data_size,0x4000
.long 0,0,0,__kernel_iram_end,0,0x3f410000
.short 0
.long 0,0
.short 0
.asciz "kernel"
.balign 16
