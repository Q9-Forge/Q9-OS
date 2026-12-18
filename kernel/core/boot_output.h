#ifndef Q9_BOOT_OUTPUT_H
#define Q9_BOOT_OUTPUT_H
/* Shared by freestanding loaders and kernels. Never gate hardware actions,
 * error messages or updater handshakes with this setting. */
#ifndef Q9_BOOT_DEBUG
#if defined(Q9X_TEST_EXIT) || defined(CONTEXT_TEST) || defined(Q9_USB_TEST_HOST) || defined(Q9_UART_UPDATE)
#define Q9_BOOT_DEBUG 1
#else
#define Q9_BOOT_DEBUG 0
#endif
#endif
#endif
