/* Firmware and the RAM updater enter at 0x8000 with caches disabled. */
.syntax unified
.arm
.section .text.boot,"ax"
.global _start
_start:
    cpsid if, #0x1f
    ldr sp, =__stack_top
    ldr r0, =__bss_start
    ldr r1, =__bss_end
    mov r2, #0
1:  cmp r0, r1
    strlo r2, [r0], #4
    blo 1b
    bl sd_boot
2:  b 2b
.section .rodata.recovery,"a"
.balign 4
.global recovery, recovery_end
recovery:
#ifdef Q9_RAM_SYSTEM
    .incbin "q9boot"
    .incbin "recovery.mods"
    .incbin "reboot.mod"  /* RAM recovery can run without a mounted disk. */
#ifdef Q9_RAM_SSH
    .incbin "wifipi.mod"
    .incbin "netip.mod"
    .incbin "q9ssh.mod"
#elif defined(Q9_RAM_SOCKETS)
    .incbin "netip.mod"
    .incbin "sockman.mod"
    .incbin "sock.mod"
    .incbin "ifconfig.mod"
    .incbin "netstat.mod"
    .incbin "tcpecho.mod"
    .incbin "ping.mod"
    .incbin "netcheck.mod"
    .incbin "wget.mod"
    .incbin "socksetup.mod"
    .incbin "q9term.mod"
#elif defined(Q9_RAM_NETGET)
    /* Bootstrap the installer for cards made before netget existed. */
    .incbin "netget.mod"
    .incbin "netsetup.mod"
#endif
#else
    .incbin "kernel.mod"
    .incbin "bootmods"
#endif
recovery_end:
