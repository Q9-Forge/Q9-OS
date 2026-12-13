#ifndef Q9_AHCI_H
#define Q9_AHCI_H
#include "q9media.h"
#include "../../common/gpt.h"

/* Supply ordered MMIO in host byte order and a dedicated contiguous DMA
 * mapping per port. sync transfers ownership of the whole mapping, including
 * any necessary cache maintenance and barriers. Serialize access per port.
 * Never recycle the mapping if stop fails (the controller may still DMA). */
#define AHCI_BYTES 8192
struct ahci_host {
    void *context;
    uint32_t (*read)(void *, unsigned offset);
    void (*write)(void *, unsigned offset, uint32_t value);
    void (*sync)(void *, void *memory, int to_device);
    void (*delay_us)(void *, unsigned us);
    uint8_t *memory;
    uint64_t bus;
};
struct ahci {
    struct ahci_host host;
    struct q9_media media;
    unsigned unit;
    uint32_t saved[4], command, interrupts;
    int active, extended, ready;
    struct q9_slice slice;
};
enum { AHCI_OK, AHCI_ABSENT, AHCI_FAILED };
int ahci_start(struct ahci *);
int ahci_read(struct ahci *, uint64_t, void *);
int ahci_select_q9(struct ahci *);
int ahci_stop(struct ahci *);
int64_t ahci_driver(void *, uint64_t, uintptr_t, uintptr_t);
#endif
