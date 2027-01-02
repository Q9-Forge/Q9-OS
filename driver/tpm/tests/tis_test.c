#include "../tis.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

struct fixture {
    uint8_t command[32], reply[32];
    unsigned sent, received, reply_size, commands, writes, release, active, missing, busy, bad;
    uint32_t now;
};

static uint8_t read_reg(void *context, unsigned reg)
{
    struct fixture *f = context;
    if (f->missing) return 255;
    if (reg == 0) return 0x80 | (f->active || f->busy ? 0x20 : 0);
    if (reg == 0xf00) return 0xd1;
    if (reg == 0xf01) return 0x15;
    if (reg == 0x18) {
        if (f->active && !f->writes) return 0xc0;
        if (!f->reply_size)
            return 0xc0 | (f->busy || (f->sent && (f->sent < 6 || f->sent < f->command[5])) ? 0x08 : 0);
        return 0x80 | (f->received < f->reply_size ? 0x10 : 0);
    }
    if (reg == 0x19) return 4;
    if (reg == 0x24) {
        assert(f->received < f->reply_size);
        return f->reply[f->received++];
    }
    return 0;
}

static void write_reg(void *context, unsigned reg, uint8_t value)
{
    struct fixture *f = context;
    ++f->writes;
    if (reg == 0 && value == 2) f->active = 1;
    else if (reg == 0 && value == 0x20) { f->active = 0; ++f->release; }
    else if (reg == 0x18 && value == 0x40) f->sent = f->received = f->reply_size = 0;
    else if (reg == 0x24) {
        assert(f->active && f->sent < sizeof(f->command));
        f->command[f->sent++] = value;
    } else if (reg == 0x18 && value == 0x20) {
        static const uint8_t header[] = {0, 0xc4, 0, 0, 0, 29};
        static const uint8_t version[] = {0, 0x30, 1, 2, 3, 4, 0, 0, 0, 'T', 'E', 'S', 'T', 0, 0};
        static const uint8_t flags[] = {0, 0x1f, 1, 0, 1};
        assert(f->command[1] == 0xc1 && f->command[9] == 0x65 && f->sent == f->command[5]);
        memset(f->reply, 0, sizeof(f->reply));
        memcpy(f->reply, header, sizeof(header));
        assert(f->command[13] == (f->commands ? 4 : 0x1a));
        if (f->commands) assert(f->sent == 22 && f->command[20] == 1 && f->command[21] == 8);
        const uint8_t *data = f->commands++ ? flags : version;
        unsigned size = f->commands == 1 ? sizeof(version) : sizeof(flags);
        memcpy(f->reply + 14, data, size);
        f->reply[13] = size;
        f->reply_size = f->reply[5] = 14 + size;
        if (f->bad) f->reply[5] = 255;
    } else assert(0);
}

static uint32_t millis(void *context) { return ((struct fixture *)context)->now++; }

int main(void)
{
    struct fixture f = {0};
    struct q9_tpm_info info;
    const struct q9_tpm_bus bus = {&f, read_reg, write_reg, millis};
    q9_tpm_probe(&bus, &info);
    assert(info.status == 7 && f.commands == 2 && f.release == 2 && !f.active);
    assert(info.major == 1 && info.minor == 2 && info.firmware_major == 3 && info.firmware_minor == 4);
    assert(info.disabled && info.deactivated);
    f = (struct fixture){.active = 1};
    q9_tpm_probe(&bus, &info);
    assert(info.status == 7 && f.commands == 2 && !f.release && f.active);
    f = (struct fixture){.bad = 1};
    q9_tpm_probe(&bus, &info);
    assert(info.status == Q9_TPM_VENDOR_PRESENT && f.commands == 1 && f.release == 1 && !f.active);
    f = (struct fixture){.missing = 1};
    q9_tpm_probe(&bus, &info);
    assert(!info.status && !f.writes);
    f = (struct fixture){.busy = 1};
    q9_tpm_probe(&bus, &info);
    assert(info.status == Q9_TPM_VENDOR_PRESENT && !f.writes);
    puts("PASS TIS version, flags, invalid response, absent TPM and occupied locality");
}
