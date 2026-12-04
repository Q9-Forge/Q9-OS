#include "dhf_emu_device.h"
#include "dhf_proto.h"
#include "dhf_transfer.h"
#include <arpa/inet.h>
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static uint8_t read_byte(void *context, unsigned int offset) {
    return dhf_emu_device_read8(context, offset);
}

static void write_byte(void *context, unsigned int offset, uint8_t value) {
    dhf_emu_device_write8(context, offset, value);
}

static void put32(uint8_t *block, unsigned int offset, uint32_t value) {
    value = htonl(value);
    memcpy(block + offset, &value, sizeof(value));
}

static uint32_t get32(const uint8_t *block, unsigned int offset) {
    uint32_t value;
    memcpy(&value, block + offset, sizeof(value));
    return ntohl(value);
}

int main(void) {
    char root[] = "/tmp/q9-dhf-port-XXXXXX";
    assert(mkdtemp(root));
    struct dhf_shared shared = {0};
    dhf_emu_device_t device;
    uint8_t ram[4096] = {0};
    uint8_t block[32] = {0};
    assert(dhf_emu_device_init_local(&device, &shared, root) == 0);
    dhf_emu_device_set_ram(&device, ram, sizeof(ram));
    struct q9_dhf_bus bus = {&device, read_byte, write_byte};
    memcpy(ram + 128, "hello.txt", 10);
    memcpy(ram + 256, "hello", 5);

    block[1] = DHF_CMD_CREATE;
    put32(block, 8, 128);
    put32(block, 16, 5);
    put32(block, 20, 3);
    put32(block, 24, 3);
    assert(q9_dhf_transfer(&bus, block) == 0);
    block[1] = DHF_CMD_WRITE;
    put32(block, 12, 256);
    put32(block, 20, 5);
    assert(q9_dhf_transfer(&bus, block) == 0 && get32(block, 20) == 5);
    block[1] = DHF_CMD_SEEK;
    put32(block, 20, 0);
    put32(block, 24, 0);
    assert(q9_dhf_transfer(&bus, block) == 0);
    block[1] = DHF_CMD_READ;
    put32(block, 12, 512);
    put32(block, 20, 5);
    assert(q9_dhf_transfer(&bus, block) == 0 && get32(block, 20) == 5);
    assert(memcmp(ram + 512, "hello", 5) == 0);
    block[1] = DHF_CMD_CLOSE;
    assert(q9_dhf_transfer(&bus, block) == 0);
    dhf_emu_device_cleanup(&device);

    char filename[512];
    snprintf(filename, sizeof(filename), "%s/hello.txt", root);
    assert(remove(filename) == 0);
    assert(rmdir(root) == 0);
    puts("PASS DHF transfer CREATE WRITE SEEK READ CLOSE");
    return 0;
}
