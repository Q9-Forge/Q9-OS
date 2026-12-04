#ifndef Q9_DHF_TRANSFER_H
#define Q9_DHF_TRANSFER_H

#include <stdint.h>

/* The protocol block has the byte layout of the existing 68k DHF device. */
#define Q9_DHF_BLOCK_SIZE 32u

struct q9_dhf_bus {
    void *context;
    uint8_t (*read_byte)(void *context, unsigned int offset);
    void (*write_byte)(void *context, unsigned int offset, uint8_t value);
};

/* Submit a serialized request. Returns zero or the negative OS-9 error code. */
int q9_dhf_transfer(const struct q9_dhf_bus *bus,
                    uint8_t block[Q9_DHF_BLOCK_SIZE]);

#endif
