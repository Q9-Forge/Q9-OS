/* BCM2711 platform contract; addresses are physical with the native MMU off. */
#ifndef Q9_PI_PCIE_H
#define Q9_PI_PCIE_H
#include <stdint.h>
#define Q9_PI_PCIE_BASE UINT64_C(0xfd500000)
#define Q9_PI_XHCI_CPU UINT64_C(0x600000000)
#define Q9_PI_XHCI_BUS UINT32_C(0xf8000000)
#define Q9_PI_DMA_LIMIT UINT64_C(0x40000000)
struct q9_pi_pcie_ops {
    void *ctx;
    uint32_t (*read)(void *, unsigned int);
    void (*write)(void *, unsigned int, uint32_t);
    void (*delay)(void *, unsigned int);
    int (*firmware_reset)(void *);
    void (*report)(void *, const char *, uint32_t);
};
/* 0 success; negative values identify the failed bring-up stage. */
int q9_pi_pcie_start(const struct q9_pi_pcie_ops *);
#endif
