//-------------------------------------------------------------------------------------------------
// File:         qata_test.c
//
// Description:  Host test of the 68k driver qata: runs the driver module in the Musashi 68000
//               emulator against a simulated ATA device and checks INIT, READ, WRITE, GETSTAT,
//               SETSTAT and TERM through the register interface (A1, A2, D0, D2 -> carry,
//               D1.w) for 8 and 16 bit, both word wirings, register stride, partitions and
//               256-byte sectors. Usage: qata_test <driver module> [<descriptor module>]
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "m68k.h"

#define RAM_SIZE    0x100000u
#define ATA_BASE    0x00F00000u
#define ATA_SIZE    0x100u
#define MOD_ADDR    0x10000u
#define ST_ADDR     0x20000u
#define PD_ADDR     0x30000u
#define BUF_ADDR    0x40000u
#define DTB_ADDR    0x50000u
#define REGS_ADDR   0x60000u
#define DD_ADDR     0x70000u
#define SENTINEL    0x00500u
#define STACK_TOP   0x0FF000u

#define DISK_SECT   4096u
#define PART_START  64u
#define PART_SIZE   2000u

static uint8_t ram[RAM_SIZE];
static uint8_t disk[DISK_SECT * 512];
static uint32_t ata_stride = 1;
static int ata_wire;          // 0: word = b0 | b1 << 8 (usual), 1: word = b0 << 8 | b1
static int ata_bus16;

// State of the simulated ATA device
static struct {
    uint8_t features, count, lba0, lba1, lba2, drive, status, error;
    uint8_t buf[512];
    int pos;
    int mode;                 // 0 idle, 1 read, 2 write
    uint32_t lba;
    int pio_set;
    int reset_seen;
} ata;

//-------------------------------------------------------------------------------------------------
// Function:     cur_lba
// Description:  LBA28 from the drive and LBA registers of the simulated device.
// Parameter:    none
// Return:       uint32_t                         sector number
//-------------------------------------------------------------------------------------------------
static uint32_t cur_lba(void)
{
    return ((uint32_t)(ata.drive & 0x0F) << 24) | ((uint32_t)ata.lba2 << 16) | ((uint32_t)ata.lba1 << 8) | ata.lba0;
}

//-------------------------------------------------------------------------------------------------
// Function:     ata_command
// Description:  Executes a command written to the command register of the simulated device.
// Parameter:    uint8_t cmd                      ATA command
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void ata_command(uint8_t cmd)
{
    ata.error = 0;
    ata.pos = 0;
    ata.mode = 0;
    switch (cmd) {
    case 0xEC: {
        uint32_t total = DISK_SECT;
        memset(ata.buf, 0, 512);
        ata.buf[120] = (uint8_t)total;
        ata.buf[121] = (uint8_t)(total >> 8);
        ata.buf[122] = (uint8_t)(total >> 16);
        ata.buf[123] = (uint8_t)(total >> 24);
        ata.mode = 1;
        ata.status = 0x50 | 0x08;
        break;
    }
    case 0xEF:
        if (ata.features == 0x03) {
            ata.pio_set = ata.count;
        }
        ata.status = 0x50;
        break;
    case 0x20:
        ata.lba = cur_lba();
        if (ata.lba >= DISK_SECT) {
            ata.status = 0x51;
            ata.error = 4;
            break;
        }
        memcpy(ata.buf, disk + (size_t)ata.lba * 512, 512);
        ata.mode = 1;
        ata.status = 0x58;
        break;
    case 0x30:
        ata.lba = cur_lba();
        if (ata.lba >= DISK_SECT) {
            ata.status = 0x51;
            ata.error = 4;
            break;
        }
        ata.mode = 2;
        ata.status = 0x58;
        break;
    default:
        ata.status = 0x51;
        ata.error = 4;
        break;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     data_done
// Description:  Ends a data phase; a write stores the buffer on the disk.
// Parameter:    none
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void data_done(void)
{
    if (ata.mode == 2) {
        memcpy(disk + (size_t)ata.lba * 512, ata.buf, 512);
    }
    ata.mode = 0;
    ata.status = 0x50;
}

//-------------------------------------------------------------------------------------------------
// Function:     ata_read
// Description:  Read access of the CPU to the device registers.
// Parameter:    uint32_t off                     offset from ATA_BASE
//               int size                         access size in bytes (1 or 2)
// Return:       uint32_t                         value read
//-------------------------------------------------------------------------------------------------
static uint32_t ata_read(uint32_t off, int size)
{
    uint32_t reg = off / ata_stride;

    if (reg == 0) {
        if (ata.mode != 1) {
            return 0;
        }
        if (size == 1) {
            uint8_t v = ata.buf[ata.pos++];
            if (ata.pos >= 512) data_done();
            return v;
        } else {
            uint8_t b0 = ata.buf[ata.pos], b1 = ata.buf[ata.pos + 1];
            ata.pos += 2;
            if (ata.pos >= 512) data_done();
            return ata_wire ? (uint32_t)(b0 << 8 | b1) : (uint32_t)(b1 << 8 | b0);
        }
    }
    switch (reg) {
    case 1: return ata.error;
    case 2: return ata.count;
    case 3: return ata.lba0;
    case 4: return ata.lba1;
    case 5: return ata.lba2;
    case 6: return ata.drive;
    case 7: return ata.status;
    default: return 0;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     ata_write
// Description:  Write access of the CPU to the device registers.
// Parameter:    uint32_t off                     offset from ATA_BASE
//               uint32_t v                       value
//               int size                         access size in bytes (1 or 2)
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void ata_write(uint32_t off, uint32_t v, int size)
{
    uint32_t reg = off / ata_stride;

    if (reg == 0) {
        if (ata.mode != 2) {
            return;
        }
        if (size == 1) {
            ata.buf[ata.pos++] = (uint8_t)v;
        } else {
            if (ata_wire) {
                ata.buf[ata.pos] = (uint8_t)(v >> 8);
                ata.buf[ata.pos + 1] = (uint8_t)v;
            } else {
                ata.buf[ata.pos] = (uint8_t)v;
                ata.buf[ata.pos + 1] = (uint8_t)(v >> 8);
            }
            ata.pos += 2;
        }
        if (ata.pos >= 512) data_done();
        return;
    }
    switch (reg) {
    case 1: ata.features = (uint8_t)v; break;
    case 2: ata.count = (uint8_t)v; break;
    case 3: ata.lba0 = (uint8_t)v; break;
    case 4: ata.lba1 = (uint8_t)v; break;
    case 5: ata.lba2 = (uint8_t)v; break;
    case 6: ata.drive = (uint8_t)v; break;
    case 7: ata_command((uint8_t)v); break;
    case 14:
        if (v & 4) ata.reset_seen = 1;
        break;
    default: break;
    }
}

// Memory interface required by Musashi: RAM plus the ATA window.

//-------------------------------------------------------------------------------------------------
// Function:     in_ata
// Description:  Tests whether an address lies in the ATA window.
// Parameter:    unsigned a                       address
// Return:       int                              1 if inside, else 0
//-------------------------------------------------------------------------------------------------
static int in_ata(unsigned a) { return a >= ATA_BASE && a < ATA_BASE + ATA_SIZE; }

//-------------------------------------------------------------------------------------------------
// Function:     m68k_read_memory_8 / _16 / _32
// Description:  Musashi memory reads (big endian).
// Parameter:    unsigned int a                   address
// Return:       unsigned int                     value read
//-------------------------------------------------------------------------------------------------
unsigned int m68k_read_memory_8(unsigned int a)
{
    a &= 0xFFFFFF;
    if (in_ata(a)) return ata_read(a - ATA_BASE, 1);
    return a < RAM_SIZE ? ram[a] : 0;
}

unsigned int m68k_read_memory_16(unsigned int a)
{
    a &= 0xFFFFFF;
    if (in_ata(a)) return ata_read(a - ATA_BASE, 2);
    return a + 1 < RAM_SIZE ? (unsigned)(ram[a] << 8 | ram[a + 1]) : 0;
}

unsigned int m68k_read_memory_32(unsigned int a)
{
    return (m68k_read_memory_16(a) << 16) | m68k_read_memory_16(a + 2);
}

//-------------------------------------------------------------------------------------------------
// Function:     m68k_write_memory_8 / _16 / _32
// Description:  Musashi memory writes (big endian).
// Parameter:    unsigned int a                   address
//               unsigned int v                   value
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void m68k_write_memory_8(unsigned int a, unsigned int v)
{
    a &= 0xFFFFFF;
    if (in_ata(a)) { ata_write(a - ATA_BASE, v, 1); return; }
    if (a < RAM_SIZE) ram[a] = (uint8_t)v;
}

void m68k_write_memory_16(unsigned int a, unsigned int v)
{
    a &= 0xFFFFFF;
    if (in_ata(a)) { ata_write(a - ATA_BASE, v, 2); return; }
    if (a + 1 < RAM_SIZE) { ram[a] = (uint8_t)(v >> 8); ram[a + 1] = (uint8_t)v; }
}

void m68k_write_memory_32(unsigned int a, unsigned int v)
{
    m68k_write_memory_16(a, v >> 16);
    m68k_write_memory_16(a + 2, v & 0xFFFF);
}

//-------------------------------------------------------------------------------------------------
// Function:     m68k_read_disassembler_16 / _32
// Description:  Memory reads for the Musashi disassembler.
// Parameter:    unsigned int a                   address
// Return:       unsigned int                     value read
//-------------------------------------------------------------------------------------------------
unsigned int m68k_read_disassembler_16(unsigned int a) { return m68k_read_memory_16(a); }
unsigned int m68k_read_disassembler_32(unsigned int a) { return m68k_read_memory_32(a); }

//-------------------------------------------------------------------------------------------------
// Function:     load_module
// Description:  Loads the driver module to MOD_ADDR.
// Parameter:    const char *path                 module file
// Return:       int                              0 on success, -1 on error
//-------------------------------------------------------------------------------------------------
static int load_module(const char *path)
{
    FILE *f = fopen(path, "rb");
    size_t n;

    if (!f) { perror(path); return -1; }
    n = fread(ram + MOD_ADDR, 1, 0x20000, f);
    fclose(f);
    return n > 0x40 ? 0 : -1;
}

//-------------------------------------------------------------------------------------------------
// Function:     rd32 / wr32
// Description:  32-bit access to the emulated memory.
// Parameter:    uint32_t a                       address
//               uint32_t v                       value (wr32)
// Return:       uint32_t                         value read (rd32)
//-------------------------------------------------------------------------------------------------
static uint32_t rd32(uint32_t a) { return m68k_read_memory_32(a); }
static void wr32(uint32_t a, uint32_t v) { m68k_write_memory_32(a, v); }

//-------------------------------------------------------------------------------------------------
// Function:     call_driver
// Description:  Calls a driver entry through the entry table of the module and runs the CPU
//               until the entry returns to the sentinel address.
// Parameter:    int slot                         0 init, 1 read, 2 write, 3 getstat, 4 setstat,
//                                                5 term
//               uint32_t a1                      A1 (descriptor or path descriptor)
//               uint32_t a2                      A2 (static storage)
//               uint32_t d0                      D0 (count or status code)
//               uint32_t d2                      D2 (logical sector number)
//               int *carry_out                   receives the carry flag
// Return:       int                              D1.w if carry is set, 0 otherwise, -1 on
//                                                timeout
//-------------------------------------------------------------------------------------------------
static int call_driver(int slot, uint32_t a1, uint32_t a2, uint32_t d0, uint32_t d2, int *carry_out)
{
    uint32_t exec = rd32(MOD_ADDR + 0x30);
    uint32_t off = (uint32_t)m68k_read_memory_16(MOD_ADDR + exec + slot * 2);
    long guard;
    int i;

    m68k_pulse_reset();
    m68k_set_reg(M68K_REG_SP, STACK_TOP);
    m68k_set_reg(M68K_REG_A7, STACK_TOP);
    wr32(STACK_TOP - 4, SENTINEL);
    m68k_set_reg(M68K_REG_A7, STACK_TOP - 4);
    for (i = 0; i < 8; i++) {
        m68k_set_reg((m68k_register_t)(M68K_REG_D0 + i), 0x11110000u + (uint32_t)i);
    }
    m68k_set_reg(M68K_REG_A1, a1);
    m68k_set_reg(M68K_REG_A2, a2);
    m68k_set_reg(M68K_REG_D0, d0);
    m68k_set_reg(M68K_REG_D2, d2);
    m68k_set_reg(M68K_REG_PC, MOD_ADDR + off);
    m68k_set_reg(M68K_REG_SR, 0x2700);
    for (guard = 0; guard < 200000; guard++) {
        m68k_execute(200);
        if (m68k_get_reg(NULL, M68K_REG_PC) == SENTINEL) break;
    }
    if (guard >= 200000) {
        printf("    timeout in the driver (pc=%06x)\n", m68k_get_reg(NULL, M68K_REG_PC));
        return -1;
    }
    *carry_out = (int)(m68k_get_reg(NULL, M68K_REG_SR) & 1);
    return *carry_out ? (int)(m68k_get_reg(NULL, M68K_REG_D1) & 0xFFFF) : 0;
}

static int failures;

//-------------------------------------------------------------------------------------------------
// Function:     check
// Description:  Prints the result of one check and counts failures.
// Parameter:    int ok                           non-zero if the check passed
//               const char *what                 description
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void check(int ok, const char *what)
{
    printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) failures++;
}

//-------------------------------------------------------------------------------------------------
// Function:     make_desc
// Description:  Builds a minimal device descriptor in RAM: the DevCon field (offset 0x3C)
//               points to the driver constants.
// Parameter:    int bus16                        0 = 8 bit, 1 = 16 bit
//               int stride                       register stride
//               int drive                        0 = master, 1 = slave
//               int part                         partition (0 = whole disk)
//               int flags                        driver flags
//               int pio                          PIO mode field
//               uint32_t lsn_off                 LSN offset
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void make_desc(int bus16, int stride, int drive, int part, int flags, int pio, uint32_t lsn_off)
{
    uint32_t c = DD_ADDR + 0x50;

    memset(ram + DD_ADDR, 0, 0x80);
    m68k_write_memory_16(DD_ADDR + 0x3C, 0x50);
    ram[c + 0] = (uint8_t)bus16;
    ram[c + 1] = (uint8_t)stride;
    ram[c + 2] = (uint8_t)drive;
    ram[c + 3] = (uint8_t)part;
    ram[c + 4] = (uint8_t)flags;
    ram[c + 5] = (uint8_t)pio;
    wr32(c + 8, lsn_off);
}

//-------------------------------------------------------------------------------------------------
// Function:     make_pd
// Description:  Builds a path descriptor in RAM (register frame, buffer, drive table, sector
//               size).
// Parameter:    uint32_t sctsiz                  logical sector size
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void make_pd(uint32_t sctsiz)
{
    memset(ram + PD_ADDR, 0, 0x100);
    wr32(PD_ADDR + 10, REGS_ADDR);
    wr32(PD_ADDR + 14, BUF_ADDR);
    wr32(PD_ADDR + 72, DTB_ADDR);
    wr32(PD_ADDR + 200, sctsiz);
}

//-------------------------------------------------------------------------------------------------
// Function:     fresh_disk
// Description:  Fills the disk with a pattern, optionally with an MBR holding partition 1, and
//               resets the device.
// Parameter:    int with_mbr                     1 = write an MBR
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void fresh_disk(int with_mbr)
{
    uint32_t i;

    for (i = 0; i < (uint32_t)sizeof(disk); i++) {
        disk[i] = (uint8_t)((i * 7 + (i >> 9) * 13) & 0xFF);
    }
    memset(disk, 0, 512);
    if (with_mbr) {
        uint8_t *e = disk + 0x1BE;
        e[4] = 0x83;
        e[8] = PART_START; e[9] = 0; e[10] = 0; e[11] = 0;
        e[12] = (uint8_t)PART_SIZE; e[13] = (uint8_t)(PART_SIZE >> 8); e[14] = 0; e[15] = 0;
        disk[510] = 0x55; disk[511] = 0xAA;
    }
    memset(&ata, 0, sizeof(ata));
    ata.status = 0x50;
}

//-------------------------------------------------------------------------------------------------
// Function:     run_init
// Description:  Clears the static storage, stores the port and calls INIT.
// Parameter:    none
// Return:       int                              error number of INIT (0 = none)
//-------------------------------------------------------------------------------------------------
static int run_init(void)
{
    int c;
    int e;

    memset(ram + ST_ADDR, 0, 0x400);
    wr32(ST_ADDR, ATA_BASE);
    e = call_driver(0, DD_ADDR, ST_ADDR, 0, 0, &c);
    return e;
}

//-------------------------------------------------------------------------------------------------
// Function:     do_rw
// Description:  Calls READ (slot 1) or WRITE (slot 2).
// Parameter:    int slot                         1 = read, 2 = write
//               uint32_t lsn                     first logical sector
//               uint32_t count                   number of sectors
//               int *carry                       receives the carry flag
// Return:       int                              error number (0 = none)
//-------------------------------------------------------------------------------------------------
static int do_rw(int slot, uint32_t lsn, uint32_t count, int *carry)
{
    return call_driver(slot, PD_ADDR, ST_ADDR, count, lsn, carry);
}

//-------------------------------------------------------------------------------------------------
// Function:     scenario
// Description:  Runs all checks for one configuration.
// Parameter:    const char *name                 title of the configuration
//               int bus16                        0 = 8 bit, 1 = 16 bit
//               int stride                       register stride
//               int wire                         word wiring of the simulated device
//               int swap                         1 = set FLG_SWAP
//               int part                         partition (0 = whole disk)
//               uint32_t sct                     logical sector size (512 or 256)
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void scenario(const char *name, int bus16, int stride, int wire, int swap, int part, uint32_t sct)
{
    int c, e, i, ok;
    uint32_t base = part ? PART_START : 0;
    uint32_t lsn_per = sct == 256 ? 2 : 1;
    uint32_t total = part ? PART_SIZE : DISK_SECT;

    printf("%s\n", name);
    fresh_disk(1);
    ata_stride = (uint32_t)stride;
    ata_wire = wire;
    ata_bus16 = bus16;
    make_desc(bus16, stride, 0, part, swap ? 2 : 0, 0, 0);
    make_pd(sct);
    e = run_init();
    check(e == 0, "INIT without error");

    // LSN 0: data and drive table
    memset(ram + BUF_ADDR, 0xEE, 2048);
    memset(ram + DTB_ADDR, 0xEE, 64);
    e = do_rw(1, 0, 1, &c);
    check(e == 0 && !c, "READ LSN 0 without error");
    ok = memcmp(ram + BUF_ADDR, disk + (size_t)base * 512, sct) == 0;
    check(ok, "LSN 0 data matches the disk");
    check(memcmp(ram + DTB_ADDR, ram + BUF_ADDR, 21) == 0 && ram[DTB_ADDR + 21] == 0xEE,
          "first 21 bytes copied into the drive table");

    // several sectors in the middle
    memset(ram + BUF_ADDR, 0xEE, 4096);
    e = do_rw(1, 9, 3, &c);
    ok = e == 0 && memcmp(ram + BUF_ADDR, disk + (size_t)base * 512 + (size_t)9 * sct, (size_t)3 * sct) == 0;
    check(ok, "READ 3 sectors from LSN 9");

    // write and check the neighbours
    {
        uint8_t keep[512 * 4];
        size_t pbase = (size_t)base * 512 + (size_t)20 * sct;
        size_t region = pbase & ~(size_t)511;

        memcpy(keep, disk + region, sizeof(keep));
        for (i = 0; i < (int)(2 * sct); i++) ram[BUF_ADDR + i] = (uint8_t)(0xA0 + i);
        e = do_rw(2, 20, 2, &c);
        check(e == 0 && !c, "WRITE 2 sectors from LSN 20");
        ok = memcmp(disk + pbase, ram + BUF_ADDR, 2 * sct) == 0;
        check(ok, "written data is at the right disk position");
        ok = 1;
        for (i = 0; i < (int)sizeof(keep); i++) {
            size_t pos = region + (size_t)i;
            if (pos >= pbase && pos < pbase + 2 * sct) continue;
            if (disk[pos] != keep[i]) ok = 0;
        }
        check(ok, "neighbouring data unchanged (read-modify-write)");
    }

    // limits
    e = do_rw(1, total * lsn_per, 1, &c);
    check(c && e == 0x00F1, "READ past the end -> QErr$Sect (0xF1)");
    e = do_rw(1, total * lsn_per - 1, 1, &c);
    check(!c, "last valid sector readable");

    // GetStat/SetStat
    wr32(REGS_ADDR + 8, 0);
    e = call_driver(3, PD_ADDR, ST_ADDR, 2, 0, &c);
    check(!c && rd32(REGS_ADDR + 8) == total, "GETSTAT Size returns the partition size");
    e = call_driver(3, PD_ADDR, ST_ADDR, 999, 0, &c);
    check(c && e == 0x00D0, "GETSTAT unknown code -> QErr$UnkSvc");
    ata.reset_seen = 0;
    e = call_driver(4, PD_ADDR, ST_ADDR, 3, 0, &c);
    check(!c && ata.reset_seen, "SETSTAT Reset triggers a soft reset");
    e = call_driver(5, DD_ADDR, ST_ADDR, 0, 0, &c);
    check(!c, "TERM without error");
}

//-------------------------------------------------------------------------------------------------
// Function:     module_scenario
// Description:  Loads a descriptor module built by mkdesc.py and checks INIT and READ with it.
// Parameter:    const char *path                 descriptor module file
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void module_scenario(const char *path)
{
    FILE *f = fopen(path, "rb");
    size_t n;
    int c, e, ok;
    uint32_t port;

    printf("Descriptor module %s\n", path);
    if (!f) {
        check(0, "descriptor module readable");
        return;
    }
    memset(ram + DD_ADDR, 0, 0x200);
    n = fread(ram + DD_ADDR, 1, 0x200, f);
    fclose(f);
    check(n > 0x48 && ram[DD_ADDR] == 0x4A && ram[DD_ADDR + 1] == 0xFC, "module header $4AFC");
    port = rd32(DD_ADDR + 0x30);
    check(port == ATA_BASE, "descriptor port = test base");
    fresh_disk(1);
    ata_stride = 1;
    ata_wire = 0;
    ata_bus16 = 0;
    make_pd(512);
    memset(ram + ST_ADDR, 0, 0x400);
    wr32(ST_ADDR, port);                      // the I/O manager stores the port here
    e = call_driver(0, DD_ADDR, ST_ADDR, 0, 0, &c);
    check(e == 0 && !c, "INIT with descriptor module without error");
    memset(ram + BUF_ADDR, 0xEE, 1024);
    e = do_rw(1, 9, 1, &c);
    ok = e == 0 && memcmp(ram + BUF_ADDR, disk + 9 * 512, 512) == 0;
    check(ok, "READ LSN 9 (whole disk per descriptor)");
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all configurations, the MBR-less disk, the PIO mode and optionally the
//               descriptor module.
// Parameter:    int argc                         argument count
//               char **argv                      driver module [, descriptor module]
// Return:       int                              0 if all checks passed, 1 on failures,
//                                                2 on usage error
//-------------------------------------------------------------------------------------------------
int main(int argc, char **argv)
{
    int e, c;

    if (argc < 2 || load_module(argv[1]) != 0) {
        fprintf(stderr, "usage: qata_test <module> [<descriptor>]\n");
        return 2;
    }
    m68k_init();
    m68k_set_cpu_type(M68K_CPU_TYPE_68000);
    m68k_write_memory_16(SENTINEL, 0x60FE);   // bra.s *

    scenario("8 bit, stride 1, partition 1, 512 bytes", 0, 1, 0, 0, 1, 512);
    scenario("8 bit, stride 4, whole disk, 512 bytes", 0, 4, 0, 0, 0, 512);
    scenario("16 bit, usual wiring + swap, stride 2, partition 1", 1, 2, 0, 1, 1, 512);
    scenario("16 bit, byte-swapped wiring without swap, stride 2, whole disk", 1, 2, 1, 0, 0, 512);
    scenario("16 bit, 256-byte sectors (deblocking), partition 1", 1, 2, 0, 1, 1, 256);
    scenario("8 bit, 256-byte sectors, whole disk", 0, 1, 0, 0, 0, 256);

    printf("Disk without MBR\n");
    fresh_disk(0);
    ata_stride = 1; ata_wire = 0;
    make_desc(0, 1, 0, 1, 0, 0, 0);
    make_pd(512);
    e = run_init();
    wr32(REGS_ADDR + 8, 0);
    call_driver(3, PD_ADDR, ST_ADDR, 2, 0, &c);
    check(e == 0 && rd32(REGS_ADDR + 8) == DISK_SECT, "without a valid MBR: whole disk from IDENTIFY");

    printf("PIO mode\n");
    fresh_disk(1);
    make_desc(0, 1, 0, 1, 0, 3, 0);
    e = run_init();
    check(e == 0 && ata.pio_set == (0x08 | 2), "SET FEATURES 03h with PIO mode 2 (0x0A)");

    if (argc > 2) module_scenario(argv[2]);

    printf("%s (%d failures)\n", failures ? "FAILED" : "ALL TESTS PASSED", failures);
    return failures ? 1 : 0;
}
