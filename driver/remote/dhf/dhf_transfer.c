/* Portable port of the byte-register transfer in dhfdrv_68k.a. */
#include "dhf_transfer.h"

#define COMMAND_OFFSET 1u
#define STATUS_OFFSET 2u
#define ARGUMENT_OFFSET 4u
#define RESULT_OFFSET 8u
#define RESULT_END 28u

int q9_dhf_transfer(const struct q9_dhf_bus *bus,
                    uint8_t block[Q9_DHF_BLOCK_SIZE]) {
    if (!bus || !block || !bus->read_byte || !bus->write_byte) {
        return -225;
    }

    /* The command write starts processing after every argument is visible. */
    for (unsigned int offset = ARGUMENT_OFFSET; offset < Q9_DHF_BLOCK_SIZE;
         offset++) {
        bus->write_byte(bus->context, offset, block[offset]);
    }
    bus->write_byte(bus->context, COMMAND_OFFSET, block[COMMAND_OFFSET]);

    block[STATUS_OFFSET] = bus->read_byte(bus->context, STATUS_OFFSET);
    for (unsigned int offset = RESULT_OFFSET; offset < RESULT_END; offset++) {
        block[offset] = bus->read_byte(bus->context, offset);
    }
    return -(int)block[STATUS_OFFSET];
}
