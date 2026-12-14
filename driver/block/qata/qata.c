//-------------------------------------------------------------------------------------------------
// File:         qata.c
//
// Description:  ATA/CompactFlash driver (True-IDE mode, PIO, polling) for the Q9 RBF file
//               manager, written for QCC as "modul driver". Supports 8- and 16-bit data bus,
//               register stride, master/slave, MBR partitions 1..4 or the whole disk, 256-byte
//               logical sectors by deblocking and setting the PIO mode.
//               Based on the public ATA/ATAPI and CF+ specifications.
// Owner:        cla / afoe
// Version:      0.14
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-25| 0.11| Named constants for ATA, sector and MBR values                           | cla
// 26-11-25| 0.12| Long line wrapped                                                        | cla
// 26-11-26| 0.13| File manager area 140 bytes (drive table), SS_VARSECT, stack 704       | cla
// 26-12-12| 0.14| SS_VARSECT reports PD_SSize of the descriptor (256 or 512)              | afoe
//---------+-----+--------------------------------------------------------------------------+------

#defmodul NAME qata
#defmodul STACK 704
#defmodul TYPE DRIVER rbf
#defmodul ENTRY init qata_init
#defmodul ENTRY read qata_read
#defmodul ENTRY write qata_write
#defmodul ENTRY getstat qata_getstat
#defmodul ENTRY setstat qata_setstat
#defmodul ENTRY term qata_term
#defmodul ENTRY trap 0

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u32;

// Q9 error numbers
#define Q9_ERR_UNKSVC   0x00d0      // unknown service (status code)
#define Q9_ERR_UNIT     0x00f0      // bad unit (empty partition entry)
#define Q9_ERR_SECT     0x00f1      // sector outside the partition
#define Q9_ERR_READ     0x00f4      // read error
#define Q9_ERR_WRITE    0x00f5      // write error
#define Q9_ERR_NOTRDY   0x00f6      // device not ready (timeout)
#define Q9_ERR_BTYP     0x00f9      // bad logical sector size

// Status codes (GetStat/SetStat)
#define Q9_SS_SIZE      2           // size of the medium in sectors
#define Q9_SS_RESET     3           // reset the device
#define Q9_SS_DEVNM     14          // device name
#define Q9_SS_VARSECT   68          // variable sector size: report it

// Offsets in the RBF path descriptor
#define Q9_PD_DEV       4           // device table entry
#define Q9_PD_RGS       10          // register frame of the caller
#define Q9_PD_BUF       14          // sector buffer
#define Q9_PD_DTB       72          // drive table
#define Q9_PD_SCTSIZ    200         // logical sector size
#define Q9_PD_SSIZE     148         // word: sector size, set for Q9_SS_VARSECT

// Offset of D2 in the register frame of the caller
#define Q9_REG_D2       8

// Device descriptor: 16-bit offset (relative to the descriptor) of the driver constants
#define Q9_DD_DEVCON    0x3c
// Device descriptor: PD_SSize of the path options (options from $48, field at +$14)
#define Q9_DD_SSIZE     0x5c

// ATA registers (index, multiplied by the stride)
#define R_DATA      0
#define R_ERROR     1
#define R_COUNT     2
#define R_LBA0      3
#define R_LBA1      4
#define R_LBA2      5
#define R_DRIVE     6
#define R_STATUS    7
#define R_CONTROL   14

// ATA status bits
#define ST_BSY      0x80
#define ST_DRDY     0x40
#define ST_DF       0x20
#define ST_DRQ      0x08
#define ST_ERR      0x01

// ATA commands
#define CMD_READ    0x20
#define CMD_WRITE   0x30
#define CMD_IDENT   0xEC
#define CMD_FEAT    0xEF

// Flags in the driver constants
#define FLG_IRQ     1               // interrupt mode (not implemented yet)
#define FLG_SWAP    2               // swap the bytes of each data word
#define FLG_MULTI   4               // multi-sector commands (not implemented yet)

#define POLL_MAX    200000L         // status polls before a timeout
#define RESET_DELAY 1000L           // status reads while the soft reset bit is set

// ATA drive/head register: LBA mode, drive select, LBA bits 24..27
#define DRV_LBA     0xE0            // LBA addressing (and the two always-one bits)
#define DRV_SLAVE_SHIFT 4           // drive number goes to bit 4
#define LBA_TOP_SHIFT   24          // LBA bits 24..27 go to the low nibble
#define LBA_TOP_MASK    0x0F

// ATA device control register
#define CTL_NIEN    0x02            // interrupts off
#define CTL_RESET   0x06            // soft reset with interrupts off (SRST | NIEN)

// Sectors
#define SECTOR_SIZE     512         // physical sector of the disk
#define SECTOR_WORDS    256         // 16-bit words per physical sector
#define HALF_SECTOR     256         // logical sector size 256: two per physical sector

// IDENTIFY DEVICE answer: words 60/61 = number of sectors in LBA mode
#define IDENT_LBA_SECTORS 120       // byte offset of word 60

// Master boot record
#define MBR_SIG_OFS0    510         // two signature bytes 0x55 0xAA
#define MBR_SIG_OFS1    511
#define MBR_SIG0        0x55
#define MBR_SIG1        0xAA
#define MBR_PARTS       0x1BE       // partition table: four entries
#define MBR_PART_SIZE   16          // size of one entry
#define MBR_PART_TYPE   4           // u8 type, 0 = empty
#define MBR_PART_START  8           // u32 first sector (little endian)
#define MBR_PART_COUNT  12          // u32 number of sectors (little endian)

// Driver constants in the device descriptor (layout defined by qata)
struct qata_cfg {
    u8 bus16;        // 0 = 8 bit, 1 = 16 bit
    u8 stride;       // distance of the ATA registers in bytes (0 counts as 1)
    u8 drive;        // 0 = master, 1 = slave
    u8 partition;    // 0 = whole disk, 1..4 = MBR entry
    u8 flags;        // FLG_*
    u8 pio_mode;     // 0 = do not set, 1..5 = PIO mode 0..4
    u16 reserved;
    u32 lsn_offset;  // added to the partition start
};

// Static storage of the driver
struct qata_stat {
    u8 rbf_hdr[140]; // owned by the file manager: port .. drive table ($36 + 84)
    u32 port;
    u8 bus16;
    u8 stride;
    u8 drive;
    u8 flags;
    u32 start;       // first sector of the partition (absolute, 512 bytes)
    u32 size;        // size in 512-byte sectors
    u16 lsize;       // logical sector size from the descriptor: 512 or 256
    u8 scratch[SECTOR_SIZE];
};

//-------------------------------------------------------------------------------------------------
// Function:     rd8
// Description:  Reads an 8-bit ATA register.
// Parameter:    struct qata_stat *st             static storage
//               int reg                          register index (R_*)
// Return:       u8                               register value
//-------------------------------------------------------------------------------------------------
static u8 rd8(struct qata_stat *st, int reg)
{
    volatile u8 *p;

    p = (volatile u8 *)(st->port + (u32)reg * st->stride);
    return *p;
}

//-------------------------------------------------------------------------------------------------
// Function:     wr8
// Description:  Writes an 8-bit ATA register.
// Parameter:    struct qata_stat *st             static storage
//               int reg                          register index (R_*)
//               int v                            value
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void wr8(struct qata_stat *st, int reg, int v)
{
    volatile u8 *p;

    p = (volatile u8 *)(st->port + (u32)reg * st->stride);
    *p = (u8)v;
}

//-------------------------------------------------------------------------------------------------
// Function:     wait_idle
// Description:  Polls the status register until BSY is clear.
// Parameter:    struct qata_stat *st             static storage
// Return:       int                              status value, or -1 on timeout
//-------------------------------------------------------------------------------------------------
static int wait_idle(struct qata_stat *st)
{
    long n;
    int s;

    for (n = 0; n < POLL_MAX; n++) {
        s = rd8(st, R_STATUS);
        if ((s & ST_BSY) == 0) {
            return s;
        }
    }
    return -1;
}

//-------------------------------------------------------------------------------------------------
// Function:     wait_drq
// Description:  Polls until the device requests data (DRQ) or reports an error.
// Parameter:    struct qata_stat *st             static storage
//               int err                          error number to return on ERR or DF
// Return:       int                              0 if ready, err, or Q9_ERR_NOTRDY on timeout
//-------------------------------------------------------------------------------------------------
static int wait_drq(struct qata_stat *st, int err)
{
    long n;
    int s;

    for (n = 0; n < POLL_MAX; n++) {
        s = rd8(st, R_STATUS);
        if ((s & ST_BSY) == 0) {
            if ((s & (ST_ERR | ST_DF)) != 0) {
                return err;
            }
            if ((s & ST_DRQ) != 0) {
                return 0;
            }
        }
    }
    return Q9_ERR_NOTRDY;
}

//-------------------------------------------------------------------------------------------------
// Function:     select_lba
// Description:  Selects the drive and loads a 28-bit LBA and the sector count.
// Parameter:    struct qata_stat *st             static storage
//               u32 lba                          absolute sector number
//               int count                        number of sectors
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void select_lba(struct qata_stat *st, u32 lba, int count)
{
    wr8(st, R_DRIVE,
        DRV_LBA | (st->drive << DRV_SLAVE_SHIFT) | (int)((lba >> LBA_TOP_SHIFT) & LBA_TOP_MASK));
    wr8(st, R_COUNT, count);
    wr8(st, R_LBA0, (int)(lba & 0xFF));
    wr8(st, R_LBA1, (int)((lba >> 8) & 0xFF));
    wr8(st, R_LBA2, (int)((lba >> 16) & 0xFF));
}

//-------------------------------------------------------------------------------------------------
// Function:     pio_in
// Description:  Reads one 512-byte sector from the data register. On a 16-bit bus the bytes
//               are stored in disk order (high byte of the word first, after FLG_SWAP).
// Parameter:    struct qata_stat *st             static storage
//               u8 *buf                          destination, 512 bytes
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void pio_in(struct qata_stat *st, u8 *buf)
{
    volatile u16 *w;
    volatile u8 *b;
    u16 v;
    int i;

    if (st->bus16) {
        w = (volatile u16 *)(st->port + R_DATA);
        for (i = 0; i < SECTOR_WORDS; i++) {
            v = *w;
            if (st->flags & FLG_SWAP) {
                v = (u16)((v << 8) | (v >> 8));
            }
            *buf++ = (u8)(v >> 8);
            *buf++ = (u8)v;
        }
    } else {
        b = (volatile u8 *)(st->port + R_DATA);
        for (i = 0; i < SECTOR_SIZE; i++) {
            *buf++ = *b;
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     pio_out
// Description:  Writes one 512-byte sector to the data register (counterpart of pio_in).
// Parameter:    struct qata_stat *st             static storage
//               u8 *buf                          source, 512 bytes
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void pio_out(struct qata_stat *st, u8 *buf)
{
    volatile u16 *w;
    volatile u8 *b;
    u16 v;
    int i;

    if (st->bus16) {
        w = (volatile u16 *)(st->port + R_DATA);
        for (i = 0; i < SECTOR_WORDS; i++) {
            v = (u16)((buf[0] << 8) | buf[1]);
            buf += 2;
            if (st->flags & FLG_SWAP) {
                v = (u16)((v << 8) | (v >> 8));
            }
            *w = v;
        }
    } else {
        b = (volatile u8 *)(st->port + R_DATA);
        for (i = 0; i < SECTOR_SIZE; i++) {
            *b = *buf++;
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     phys_read
// Description:  Reads one physical 512-byte sector (READ SECTORS).
// Parameter:    struct qata_stat *st             static storage
//               u32 lba                          absolute sector number
//               u8 *buf                          destination, 512 bytes
// Return:       int                              0, Q9_ERR_READ or Q9_ERR_NOTRDY
//-------------------------------------------------------------------------------------------------
static int phys_read(struct qata_stat *st, u32 lba, u8 *buf)
{
    int e;

    if (wait_idle(st) < 0) {
        return Q9_ERR_NOTRDY;
    }
    select_lba(st, lba, 1);
    wr8(st, R_STATUS, CMD_READ);
    e = wait_drq(st, Q9_ERR_READ);
    if (e != 0) {
        return e;
    }
    pio_in(st, buf);
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     phys_write
// Description:  Writes one physical 512-byte sector (WRITE SECTORS) and waits for completion.
// Parameter:    struct qata_stat *st             static storage
//               u32 lba                          absolute sector number
//               u8 *buf                          source, 512 bytes
// Return:       int                              0, Q9_ERR_WRITE or Q9_ERR_NOTRDY
//-------------------------------------------------------------------------------------------------
static int phys_write(struct qata_stat *st, u32 lba, u8 *buf)
{
    int e;
    int s;

    if (wait_idle(st) < 0) {
        return Q9_ERR_NOTRDY;
    }
    select_lba(st, lba, 1);
    wr8(st, R_STATUS, CMD_WRITE);
    e = wait_drq(st, Q9_ERR_WRITE);
    if (e != 0) {
        return e;
    }
    pio_out(st, buf);
    s = wait_idle(st);
    if (s < 0) {
        return Q9_ERR_NOTRDY;
    }
    if ((s & (ST_ERR | ST_DF)) != 0) {
        return Q9_ERR_WRITE;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     le32
// Description:  Reads a little-endian 32-bit value.
// Parameter:    u8 *p                            first byte
// Return:       u32                              value
//-------------------------------------------------------------------------------------------------
static u32 le32(u8 *p)
{
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

//-------------------------------------------------------------------------------------------------
// Function:     identify
// Description:  Runs IDENTIFY DEVICE and returns the number of LBA28 sectors (words 60/61).
// Parameter:    struct qata_stat *st             static storage
//               u32 *sectors                     receives the sector count
// Return:       int                              0, Q9_ERR_READ or Q9_ERR_NOTRDY
//-------------------------------------------------------------------------------------------------
static int identify(struct qata_stat *st, u32 *sectors)
{
    int e;

    if (wait_idle(st) < 0) {
        return Q9_ERR_NOTRDY;
    }
    wr8(st, R_DRIVE, DRV_LBA | (st->drive << DRV_SLAVE_SHIFT));
    wr8(st, R_STATUS, CMD_IDENT);
    e = wait_drq(st, Q9_ERR_READ);
    if (e != 0) {
        return e;
    }
    pio_in(st, st->scratch);
    // pio_in stores the data in disk order: word n = scratch[2n] | scratch[2n+1] << 8, so
    // words 60/61 start at byte 120 as a little-endian value.
    *sectors = le32(st->scratch + IDENT_LBA_SECTORS);
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     set_features
// Description:  Runs SET FEATURES with a sub-command and its value.
// Parameter:    struct qata_stat *st             static storage
//               int feature                      sub-command (e.g. 0x03 = transfer mode)
//               int value                        value for the sector count register
// Return:       int                              0 or Q9_ERR_NOTRDY
//-------------------------------------------------------------------------------------------------
static int set_features(struct qata_stat *st, int feature, int value)
{
    if (wait_idle(st) < 0) {
        return Q9_ERR_NOTRDY;
    }
    wr8(st, R_DRIVE, DRV_LBA | (st->drive << DRV_SLAVE_SHIFT));
    wr8(st, R_ERROR, feature);
    wr8(st, R_COUNT, value);
    wr8(st, R_STATUS, CMD_FEAT);
    if (wait_idle(st) < 0) {
        return Q9_ERR_NOTRDY;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     find_partition
// Description:  Sets start and size of the medium: the MBR entry 1..4, or the whole disk
//               (size from IDENTIFY) for partition 0 or without a valid MBR signature.
// Parameter:    struct qata_stat *st             static storage
//               int part                         partition number (0 = whole disk)
// Return:       int                              0, Q9_ERR_UNIT for an empty entry, or the
//                                                error of identify/phys_read
//-------------------------------------------------------------------------------------------------
static int find_partition(struct qata_stat *st, int part)
{
    u8 *e;
    u32 total;
    int err;

    err = identify(st, &total);
    if (err != 0) {
        return err;
    }
    st->start = 0;
    st->size = total;
    if (part < 1 || part > 4) {
        return 0;
    }
    err = phys_read(st, 0, st->scratch);
    if (err != 0) {
        return err;
    }
    if (st->scratch[MBR_SIG_OFS0] != MBR_SIG0 || st->scratch[MBR_SIG_OFS1] != MBR_SIG1) {
        return 0;
    }
    e = st->scratch + MBR_PARTS + (part - 1) * MBR_PART_SIZE;
    if (e[MBR_PART_TYPE] == 0) {
        return Q9_ERR_UNIT;
    }
    st->start = le32(e + MBR_PART_START);
    st->size = le32(e + MBR_PART_COUNT);
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     qata_init
// Description:  Driver entry INIT: takes the configuration from the device descriptor, sets
//               the PIO mode if requested and determines the partition.
// Parameter:    void *dd                         device descriptor (A1)
//               void *stp                        static storage (A2), port already stored
// Return:       int                              0 or Q9 error number
//-------------------------------------------------------------------------------------------------
modul driver int qata_init(void *dd, void *stp)
{
    struct qata_stat *st;
    struct qata_cfg *cfg;
    u8 *d;
    int err;

    st = (struct qata_stat *)stp;
    d = (u8 *)dd;
    cfg = (struct qata_cfg *)(d + (((u32)d[Q9_DD_DEVCON] << 8) | d[Q9_DD_DEVCON + 1]));
    st->port = *(u32 *)stp;
    st->bus16 = cfg->bus16;
    st->stride = cfg->stride ? cfg->stride : 1;
    st->drive = cfg->drive & 1;
    st->flags = cfg->flags;
    st->lsize = (u16)(((u32)d[Q9_DD_SSIZE] << 8) | d[Q9_DD_SSIZE + 1]);
    if (st->lsize != HALF_SECTOR) {
        st->lsize = SECTOR_SIZE;    // 0 or any other value: the physical size
    }
    if (cfg->pio_mode != 0) {
        err = set_features(st, 0x03, 0x08 | (cfg->pio_mode - 1));
        if (err != 0) {
            return err;
        }
    }
    err = find_partition(st, cfg->partition);
    if (err != 0) {
        return err;
    }
    st->start += cfg->lsn_offset;
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     transfer
// Description:  Reads or writes count logical sectors from lsn on. A logical sector size of
//               256 is mapped to halves of physical sectors (read-modify-write when writing).
// Parameter:    void *pdp                        path descriptor
//               struct qata_stat *st             static storage
//               int count                        number of logical sectors
//               u32 lsn                          first logical sector
//               int write                        1 = write, 0 = read
// Return:       int                              0, Q9_ERR_BTYP, Q9_ERR_SECT or a device error
//-------------------------------------------------------------------------------------------------
static int transfer(void *pdp, struct qata_stat *st, int count, u32 lsn, int write)
{
    u8 *pd;
    u8 *buf;
    u32 ssz;
    u32 lba;
    int half;
    int err;

    pd = (u8 *)pdp;
    buf = *(u8 **)(pd + Q9_PD_BUF);
    ssz = *(u32 *)(pd + Q9_PD_SCTSIZ);
    if (ssz == 0) {
        ssz = SECTOR_SIZE;
    }
    if (ssz != SECTOR_SIZE && ssz != HALF_SECTOR) {
        return Q9_ERR_BTYP;
    }
    while (count > 0) {
        if (ssz == SECTOR_SIZE) {
            lba = lsn;
            if (lba >= st->size) {
                return Q9_ERR_SECT;
            }
            if (write) {
                err = phys_write(st, st->start + lba, buf);
            } else {
                err = phys_read(st, st->start + lba, buf);
            }
        } else {
            lba = lsn >> 1;
            half = (int)(lsn & 1) * HALF_SECTOR;
            if (lba >= st->size) {
                return Q9_ERR_SECT;
            }
            err = phys_read(st, st->start + lba, st->scratch);
            if (err == 0 && write) {
                int i;

                for (i = 0; i < HALF_SECTOR; i++) {
                    st->scratch[half + i] = buf[i];
                }
                err = phys_write(st, st->start + lba, st->scratch);
            } else if (err == 0) {
                int i;

                for (i = 0; i < HALF_SECTOR; i++) {
                    buf[i] = st->scratch[half + i];
                }
            }
        }
        if (err != 0) {
            return err;
        }
        buf += ssz;
        lsn++;
        count--;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     qata_read
// Description:  Driver entry READ. After reading LSN 0 the first 21 bytes (disk description)
//               are copied into the drive table.
// Parameter:    void *pd                         path descriptor (A1)
//               void *stp                        static storage (A2)
//               int count                        number of sectors (D0)
//               int lsn                          first logical sector (D2)
// Return:       int                              0 or Q9 error number
//-------------------------------------------------------------------------------------------------
modul driver int qata_read(void *pd, void *stp, int count, int lsn)
{
    struct qata_stat *st;
    u8 *buf;
    u8 *dtb;
    int err;
    int i;

    st = (struct qata_stat *)stp;
    buf = *(u8 **)((u8 *)pd + Q9_PD_BUF);
    err = transfer(pd, st, count, (u32)lsn, 0);
    if (err != 0) {
        return err;
    }
    if (lsn == 0 && count > 0) {
        dtb = *(u8 **)((u8 *)pd + Q9_PD_DTB);
        if (dtb != 0) {
            for (i = 0; i < 21; i++) {
                dtb[i] = buf[i];
            }
        }
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     qata_write
// Description:  Driver entry WRITE.
// Parameter:    void *pd                         path descriptor (A1)
//               void *stp                        static storage (A2)
//               int count                        number of sectors (D0)
//               int lsn                          first logical sector (D2)
// Return:       int                              0 or Q9 error number
//-------------------------------------------------------------------------------------------------
modul driver int qata_write(void *pd, void *stp, int count, int lsn)
{
    return transfer(pd, (struct qata_stat *)stp, count, (u32)lsn, 1);
}

//-------------------------------------------------------------------------------------------------
// Function:     qata_getstat
// Description:  Driver entry GETSTAT. Size returns the number of 512-byte sectors in D2 of
//               the caller; VarSect reports the logical sector size of the descriptor.
// Parameter:    void *pd                         path descriptor (A1)
//               void *stp                        static storage (A2)
//               int code                         status code (Q9_SS_*)
//               int unused                       not used
// Return:       int                              0 or Q9_ERR_UNKSVC
//-------------------------------------------------------------------------------------------------
modul driver int qata_getstat(void *pd, void *stp, int code, int unused)
{
    struct qata_stat *st;
    u8 *regs;

    st = (struct qata_stat *)stp;
    regs = *(u8 **)((u8 *)pd + Q9_PD_RGS);
    if (code == Q9_SS_SIZE) {
        *(u32 *)(regs + Q9_REG_D2) = st->size;
        return 0;
    }
    if (code == Q9_SS_VARSECT) {
        *(u16 *)((u8 *)pd + Q9_PD_SSIZE) = st->lsize;
        return 0;
    }
    return Q9_ERR_UNKSVC;
}

//-------------------------------------------------------------------------------------------------
// Function:     qata_setstat
// Description:  Driver entry SETSTAT. Reset pulses SRST in the control register and waits
//               until the device is idle.
// Parameter:    void *pd                         path descriptor (A1)
//               void *stp                        static storage (A2)
//               int code                         status code (Q9_SS_*)
//               int unused                       not used
// Return:       int                              0, Q9_ERR_NOTRDY or Q9_ERR_UNKSVC
//-------------------------------------------------------------------------------------------------
modul driver int qata_setstat(void *pd, void *stp, int code, int unused)
{
    struct qata_stat *st;
    long n;

    st = (struct qata_stat *)stp;
    if (code == Q9_SS_RESET) {
        wr8(st, R_CONTROL, CTL_RESET);
        for (n = 0; n < RESET_DELAY; n++) {
            rd8(st, R_STATUS);
        }
        wr8(st, R_CONTROL, CTL_NIEN);
        return wait_idle(st) < 0 ? Q9_ERR_NOTRDY : 0;
    }
    return Q9_ERR_UNKSVC;
}

//-------------------------------------------------------------------------------------------------
// Function:     qata_term
// Description:  Driver entry TERM; nothing to release.
// Parameter:    void *dd                         device descriptor (A1)
//               void *stp                        static storage (A2)
// Return:       int                              0
//-------------------------------------------------------------------------------------------------
modul driver int qata_term(void *dd, void *stp)
{
    return 0;
}
