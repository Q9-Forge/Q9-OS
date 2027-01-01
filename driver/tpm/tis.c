#include "tis.h"

enum {
    ACCESS = 0x00, STS = 0x18, FIFO = 0x24, DID_VID = 0xf00, RID = 0xf04,
    VALID = 0x80, REQUEST = 0x02, ACTIVE = 0x20, READY = 0x40, GO = 0x20,
    DATA = 0x10, EXPECT = 0x08, HEADER = 10, LIMIT = 128, TIMEOUT = 750
};

static uint32_t be(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] << 24 | (uint32_t)bytes[1] << 16 |
           (uint32_t)bytes[2] << 8 | bytes[3];
}

static uint32_t le_register(const struct q9_tpm_bus *bus, unsigned reg, unsigned count)
{
    uint32_t value = 0;
    for (unsigned i = 0; i < count; ++i) value |= (uint32_t)bus->read(bus->context, reg + i) << (8 * i);
    return value;
}

static int wait_status(const struct q9_tpm_bus *bus, unsigned reg, uint8_t mask, uint8_t expected)
{
    uint32_t start = bus->millis(bus->context);
    do {
        uint8_t value = bus->read(bus->context, reg);
        if (value != 255 && (value & mask) == expected) return 0;
    } while (bus->millis(bus->context) - start < TIMEOUT);
    return -1;
}

static unsigned burst(const struct q9_tpm_bus *bus)
{
    uint32_t start = bus->millis(bus->context);
    do {
        unsigned count = le_register(bus, STS + 1, 2);
        if (count && count != 65535) return count;
    } while (bus->millis(bus->context) - start < TIMEOUT);
    return 0;
}

static int drain(const struct q9_tpm_bus *bus, uint8_t *bytes, unsigned size)
{
    while (size) {
        if (wait_status(bus, STS, VALID | DATA, VALID | DATA)) return -1;
        unsigned count = burst(bus);
        if (!count) return -1;
        if (count > size) count = size;
        size -= count;
        while (count--) *bytes++ = bus->read(bus->context, FIFO);
    }
    return 0;
}

/* Firmware may hand over locality zero already active. Preserve that
 * ownership and leave any buffered command or response alone. */
static int transact(const struct q9_tpm_bus *bus, const uint8_t *bytes, unsigned size, uint8_t *reply)
{
    if (wait_status(bus, ACCESS, VALID, VALID)) return -1;
    int acquire = !(bus->read(bus->context, ACCESS) & ACTIVE);
    if (acquire) {
        bus->write(bus->context, ACCESS, REQUEST);
        if (wait_status(bus, ACCESS, VALID | ACTIVE, VALID | ACTIVE)) return -2;
    } else if (wait_status(bus, STS, VALID | DATA | EXPECT, VALID)) return -1;
    int result = -3;
    bus->write(bus->context, STS, READY);
    if (wait_status(bus, STS, READY, READY)) goto done;
    result = -4;
    while (size > 1) {
        unsigned count = burst(bus);
        if (!count) goto done;
        if (count >= size) count = size - 1;
        size -= count;
        while (count--) bus->write(bus->context, FIFO, *bytes++);
        if (wait_status(bus, STS, VALID | EXPECT, VALID | EXPECT)) goto done;
    }
    if (!burst(bus)) goto done;
    bus->write(bus->context, FIFO, *bytes);
    if (wait_status(bus, STS, VALID | EXPECT, VALID)) goto done;
    bus->write(bus->context, STS, GO);
    result = -5;
    if (drain(bus, reply, HEADER)) goto done;
    unsigned length = be(reply + 2);
    result = -6;
    if (length < HEADER || length > LIMIT || drain(bus, reply + HEADER, length - HEADER) ||
        wait_status(bus, STS, VALID | DATA, VALID)) goto done;
    result = (int)length;
done:
    bus->write(bus->context, STS, READY);
    if (acquire) bus->write(bus->context, ACCESS, ACTIVE);
    return result;
}

static int capability(const struct q9_tpm_bus *bus, const uint8_t *request, unsigned size,
                       uint8_t *reply, uint32_t *result, uint8_t *stage)
{
    int length = transact(bus, request, size, reply);
    if (length < HEADER) { *stage = (uint8_t)-length; return -1; }
    *stage = 0;
    *result = be(reply + 6);
    if (*result || reply[0] != 0 || reply[1] != 0xc4 ||
        length < HEADER + 4 || be(reply + HEADER) != (uint32_t)(length - HEADER - 4))
        return -1;
    return length - HEADER - 4;
}

void q9_tpm_probe(const struct q9_tpm_bus *bus, struct q9_tpm_info *info)
{
    *info = (struct q9_tpm_info){.version_result = UINT32_MAX, .flags_result = UINT32_MAX};
    uint32_t id = le_register(bus, DID_VID, 4);
    info->access = bus->read(bus->context, ACCESS);
    if (!id || (id & 0xffff) == 0xffff || !(info->access & VALID)) return;
    info->vendor_device = id;
    info->revision = bus->read(bus->context, RID);
    info->status = Q9_TPM_VENDOR_PRESENT;
    static const uint8_t version[] = {
        0, 0xc1, 0, 0, 0, 18, 0, 0, 0, 0x65, 0, 0, 0, 0x1a, 0, 0, 0, 0
    };
    uint8_t reply[LIMIT];
    int length = capability(bus, version, sizeof(version), reply, &info->version_result, &info->transport_stage);
    const uint8_t *value = reply + HEADER + 4;
    if (length < 15 || value[0] != 0 || value[1] != 0x30) return;
    info->status |= Q9_TPM_VERSION;
    info->major = value[2];
    info->minor = value[3];
    info->firmware_major = value[4];
    info->firmware_minor = value[5];
    if (info->major != 1 || info->minor != 2) return;
    static const uint8_t flags[] = {
        0, 0xc1, 0, 0, 0, 22, 0, 0, 0, 0x65, 0, 0, 0, 4, 0, 0, 0, 4, 0, 0, 1, 8
    };
    length = capability(bus, flags, sizeof(flags), reply, &info->flags_result, &info->transport_stage);
    if (length >= 5 && value[0] == 0 && value[1] == 0x1f && value[2] < 2 && value[4] < 2) {
        info->status |= Q9_TPM_FLAGS;
        info->disabled = value[2];
        info->deactivated = value[4];
    }
}
