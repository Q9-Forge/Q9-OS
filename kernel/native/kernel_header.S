/* Reserved on-disk Q9 header, patched after the ELF is linked. */
.section .module_header, "a"
.global q9a_kernel_module
q9a_kernel_module:
    .zero 0x58
.section .rodata.kernelname, "a"
.global q9a_kernel_name
q9a_kernel_name:
    .asciz "kernel"
