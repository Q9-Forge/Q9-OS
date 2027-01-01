//-------------------------------------------------------------------------------------------------
// File:         rbffm.c
//
// Description:  Native RBF file manager (module "rbf") for the 64-bit ports. It adapts the shared
//               disk code of the 32-bit manager (q9rbf.c: classic OS-9 RBF and OS-9000 RBF in both
//               byte orders) to the native block-manager interface that fatfm uses: Q9D_START
//               with a q9_block_manager_config, Q9D_FILE_JOB with path-based jobs. Sector I/O
//               goes through the shared block driver (sdpi on the Pi 400), relative to one MBR
//               partition or the whole device.
//               "<device>@" opens the raw partition (OS-9 convention) for format: byte reads and
//               writes within the partition, GetStat 0x26 (SS_DSize) returns its sector count.
//               Raw writes into a FAT partition are refused.
//               IOMan serializes the calls of one instance; mutable state is per instance.
// Owner:        afoe / ada
// Version:      0.12
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-29| 0.10| Initial version (Pi 400): classic and OS-9000 RBF, raw partition access  | ada
// 27-01-01| 0.11| Cache of eight sectors for directory searches                            | cla
// 27-01-01| 0.12| Time stamps of new and changed files from the system clock               | cla
//---------+-----+--------------------------------------------------------------------------+------

#define Q9RBF_NO_DISPATCH 1             // the native entry below replaces q9rbfx_dispatch
#include "../rbf_common/q9rbf.c"
#include <string.h>
#include "../../../include/q9io_abi.h"
#include "../../../include/q9block_manager.h"

#define RBF_PATHS       32U             // native path numbers per volume (as fatfm)
#define CACHE_SECTORS   8U              // recently used sectors, written through
#define RBF_SS_DSIZE    0x26U           // GetStat: size of the device in sectors (OS-9 SS_DSize)

// OS-9 error numbers that q9errno.h does not name (fatfm uses the same numbers).
#define Q9_ERR_SECT     0xF1U           // E$Sect: sector number out of range
#define Q9_ERR_WP       0xF2U           // E$WP: write protected
#define Q9_ERR_READ     0xF4U           // E$Read: read error
#define Q9_ERR_WRITE    0xF5U           // E$Write: write error
#define Q9_ERR_BTYP     0xF9U           // E$BTyp: bad type (no RBF volume or partition)
#define Q9_ERR_SHARE    0xFDU           // E$Share: non-sharable file busy

static struct q9_block_manager_config config;
static unsigned configured;
static unsigned broken;                 // a failed block access stops further writes
static uint64_t partition_start;        // first sector of the volume on the device
static uint32_t partition_sectors;      // 0 until the partition has been located
static unsigned partition_fat;          // the MBR entry names a FAT type: no raw writes

// Directory searches read one entry at a time. The cache saves them a card access per entry.
static struct {
    uint64_t sector;
    unsigned valid;
    uint8_t data[512];
} cache[CACHE_SECTORS];
static unsigned cache_next;             // slot that the next new sector replaces

static struct path {
    unsigned used, mode, raw;
    uint32_t position;                  // raw paths: byte position in the partition
    Q9RBFX_PathDesc pd;
    char name[256];
} paths[RBF_PATHS];

static Q9_DevList device;
static Q9_RbfDrvDispatch driver;

uint32_t q9rbfx_drv_initcall(void *entry, void *globals) { (void)entry; (void)globals; return 0; }

//-------------------------------------------------------------------------------------------------
// Function:     q9rbfx_kcall
// Description:  Kernel calls of the shared disk code. Only Q$Time is needed here; the clock comes
//               with the start configuration. Time stamps stay 0 while the clock is not set.
// Parameter:    void *block                      parameter block of the 32-bit service interface
// Return:       uint32_t                         0 or an OS error
//-------------------------------------------------------------------------------------------------
uint32_t q9rbfx_kcall(void *block)
{
    uint8_t *b = block;
    if (q9_getle16(b, Q9_PB_CODE) != Q9_SVC_TIME || !config.seconds) return Q9_ERR_UNKSVC;
    q9_putle32(b, Q9X_TIME_SECONDS, config.seconds());
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     block
// Description:  Read or write one device sector through the block driver. Writes always reach the
//               driver before the cached copy changes.
// Parameter:    uint64_t op                      Q9D_BLOCK_READ or Q9D_BLOCK_WRITE
//               uint64_t sector                  absolute device sector
//               void *buffer                     512-byte buffer
// Return:       int                              0 or driver error (sets broken)
//-------------------------------------------------------------------------------------------------
static int block(uint64_t op, uint64_t sector, void *buffer)
{
    unsigned slot = 0;
    while (slot < CACHE_SECTORS && (!cache[slot].valid || cache[slot].sector != sector)) ++slot;
    if (slot < CACHE_SECTORS && op == Q9D_BLOCK_READ) {
        memcpy(buffer, cache[slot].data, sizeof(cache[slot].data));
        return 0;
    }
    if (slot == CACHE_SECTORS) {
        slot = cache_next;
        cache_next = (cache_next + 1U) % CACHE_SECTORS;
    }
    cache[slot].valid = 0;
    struct q9a_block_read r = {sector, buffer};
    int n = (int)q9a_driver_call(&config.block, op, (uintptr_t)&r, sizeof(r));
    if (n) {
        broken = 1;
        return n;
    }
    memcpy(cache[slot].data, buffer, sizeof(cache[slot].data));
    cache[slot].sector = sector;
    cache[slot].valid = 1;
    return 0;
}

static uint32_t disk_read(void *globals, Q9_DevList *dev, uint32_t lsn, uint8_t *buf)
{
    (void)globals; (void)dev;
    if (!partition_sectors || lsn >= partition_sectors) return Q9_ERR_SECT;
    return block(Q9D_BLOCK_READ, partition_start + lsn, buf) ? Q9_ERR_READ : Q9_ERR_OK;
}

static uint32_t disk_write(void *globals, Q9_DevList *dev, uint32_t lsn, const uint8_t *buf)
{
    (void)globals; (void)dev;
    if (!(config.mode & 2U) || broken) return Q9_ERR_WP;
    if (!partition_sectors || lsn >= partition_sectors) return Q9_ERR_SECT;
    return block(Q9D_BLOCK_WRITE, partition_start + lsn, (void *)buf) ? Q9_ERR_WRITE : Q9_ERR_OK;
}

static uint32_t little32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

//-------------------------------------------------------------------------------------------------
// Function:     locate
// Description:  Find the volume on the device: the whole device or one MBR primary partition.
// Return:       int                              0 or negative error
//-------------------------------------------------------------------------------------------------
static int locate(void)
{
    struct q9a_block_info info;
    uint8_t mbr[512];

    if (!configured) return -Q9_ERR_NOTRDY;
    if (broken) return -Q9_ERR_WRITE;
    if (partition_sectors) return 0;
    if (q9a_driver_call(&config.block, Q9D_BLOCK_INFO, (uintptr_t)&info, sizeof(info)))
        return -Q9_ERR_NOTRDY;
    if (info.sector_size != 512U || info.sectors < 2U) return -Q9_ERR_BTYP;
    if (info.read_only) config.mode &= ~2U;
    if (config.partition == Q9_BLOCK_MANAGER_VOLUME) {
        partition_start = 0;
        partition_sectors = info.sectors > UINT32_MAX ? UINT32_MAX : (uint32_t)info.sectors;
        return 0;
    }
    if (block(Q9D_BLOCK_READ, 0, mbr)) return -Q9_ERR_READ;
    if (mbr[510] != 0x55U || mbr[511] != 0xaaU) return -Q9_ERR_BTYP;
    const uint8_t *p = mbr + 446U + 16U * (config.partition - 1U);
    uint32_t start = little32(p + 8U), count = little32(p + 12U);
    if (!p[4] || !start || !count || (uint64_t)start + count > info.sectors) return -Q9_ERR_BTYP;
    partition_fat = p[4] == 0x01U || p[4] == 0x04U || p[4] == 0x06U || p[4] == 0x0bU ||
                    p[4] == 0x0cU || p[4] == 0x0eU;
    partition_start = start;
    partition_sectors = count;
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     pathname
// Description:  Check that a job name belongs to this device; detect the raw form "<dev>@".
// Parameter:    const char *input                pathname from IOMan
//               char out[256]                    copy for the RBF path walk
//               unsigned *raw                    1 for "<dev>@"
// Return:       int                              0 or negative error
//-------------------------------------------------------------------------------------------------
static int pathname(const char *input, char out[256], unsigned *raw)
{
    unsigned i = 0, n;
    if (!input) return -Q9_ERR_BPNAM;
    while (config.device[i]) {
        if (input[i] != config.device[i]) return -Q9_ERR_BPNAM;
        ++i;
    }
    *raw = input[i] == '@' && !input[i + 1];
    if (input[i] && input[i] != '/' && !*raw) return -Q9_ERR_BPNAM;
    for (n = 0; n < 255U && input[n]; ++n) out[n] = input[n];
    if (input[n]) return -Q9_ERR_BPNAM;
    out[n] = 0;
    return 0;
}

static int fail(uint32_t err) { return err == Q9_ERR_OK ? 0 : -(int)err; }

static void prepare(Q9RBFX_PathDesc *pd, const char *name, unsigned mode, uint32_t owner)
{
    memset(pd, 0, sizeof(*pd));
    pd->com.dev = &device;
    pd->com.name = (uint8_t *)name;
    pd->com.mode = (uint16_t)((mode & 7U) | (mode & Q9A_MODE_DIR ? MODE_DIR : 0U));
    pd->com.owner.gu.group = (uint16_t)(owner >> 16);
    pd->com.owner.gu.user = (uint16_t)owner;
}

//-------------------------------------------------------------------------------------------------
// Function:     classic_empty
// Description:  A classic directory may be deleted only when it holds no entry besides . and ..
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_DNE or a read error
//-------------------------------------------------------------------------------------------------
static uint32_t classic_empty(Q9RBFX_PathDesc *pd)
{
    uint8_t entry[Q9RBF_DIR_ENT_SIZE];
    uint32_t got, err;
    pd->file_pos = 0;
    while ((err = rbf_read_buf(pd, entry, sizeof(entry), 0, &got)) == Q9_ERR_OK && got == sizeof(entry)) {
        if (!entry[0]) continue;
        if (entry[0] == ('.' | 0x80U)) continue;
        if (entry[0] == '.' && entry[1] == ('.' | 0x80U)) continue;
        return Q9_ERR_DNE;
    }
    return err == Q9_ERR_EOF ? Q9_ERR_OK : err;
}

//-------------------------------------------------------------------------------------------------
// Function:     raw_fd
// Description:  Copy the first bytes of a file descriptor in its disk layout, as SS_FD of the
//               32-bit manager does: classic RBF, or OS-9000 (recognized by its sync word).
//               Q9-Tools dir and the runtime's stat handle both layouts.
//-------------------------------------------------------------------------------------------------
static int raw_fd(Q9RBFX_PathDesc *pd, uint32_t lsn, uint8_t *out, uint32_t count)
{
    uint8_t fd[Q9RBF_SEC_SIZE];
    if (!lsn || lsn >= pd->dd_tot) return -Q9_ERR_PARAM;
    uint32_t err = sec_read(&device, lsn, fd);
    if (err) return fail(err);
    memcpy(out, fd, count);
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     open_path
// Description:  Open or create a file or directory, or the raw partition.
//-------------------------------------------------------------------------------------------------
static int open_path(const struct q9a_rfm_job *j)
{
    unsigned id = j->path, mode = j->mode, raw;
    if (id >= RBF_PATHS || paths[id].used) return -Q9_ERR_PTHFUL;
    unsigned allowed = mode & 0x100U ? (0x2100U | 0x10U | 0x20U | 0x40U | 7U) : (0x80U | 0x40U | 7U);
    if (mode & ~allowed || ((mode & Q9A_MODE_DIR) && (mode & 2U))) return -Q9_ERR_BMODE;
    if ((mode & 2U) && !(config.mode & 2U)) return -Q9_ERR_WP;
    struct path *p = &paths[id];
    memset(p, 0, sizeof(*p));
    int n = pathname(j->name, p->name, &raw);
    if (n) return n;
    if (raw) {
        if (mode & (0x100U | Q9A_MODE_DIR)) return -Q9_ERR_BMODE;
        if ((mode & 2U) && partition_fat) return -Q9_ERR_PERMIT;
        p->used = 1; p->raw = 1; p->mode = mode;
        return 0;
    }
    prepare(&p->pd, p->name, mode, j->owner);
    uint32_t err;
    if (mode & 0x100U) {
        err = rbf_open(&p->pd, 0);
        if (err == Q9_ERR_OK) {
            if (mode & Q9A_MODE_EXCL) return -Q9_ERR_CEF;
            if (p->pd.is_dir) return -Q9_ERR_BMODE;
            if (!(mode & Q9A_MODE_APPEND)) {
                uint8_t size[4] = {0};
                err = rbf_setstat_param(&p->pd, SS_SIZE, size);
            }
        } else if (err == Q9_ERR_PNNF) {
            prepare(&p->pd, p->name, mode, j->owner);
            err = rbf_create(&p->pd, 0);
        }
        if (err == Q9_ERR_OK && (mode & Q9A_MODE_SIZE) && j->initial_size) {
            uint8_t size[4];
            q9_putle32(size, 0, j->initial_size);
            err = rbf_setstat_param(&p->pd, SS_SIZE, size);
        }
        if (err != Q9_ERR_OK) return fail(err);
        p->pd.file_pos = mode & Q9A_MODE_APPEND ? p->pd.file_size : 0U;
    } else {
        err = rbf_open(&p->pd, (mode & Q9A_MODE_DIR) != 0U);
        if (err != Q9_ERR_OK) return fail(err);
        if (p->pd.is_dir && !(mode & Q9A_MODE_DIR) && (mode & 2U)) return -Q9_ERR_BMODE;
    }
    for (unsigned i = 0; i < RBF_PATHS; ++i)
        if (i != id && paths[i].used && !paths[i].raw && paths[i].pd.fd_lsn == p->pd.fd_lsn &&
            ((mode | paths[i].mode) & Q9A_MODE_SHARE)) return -Q9_ERR_SHARE;
    p->used = 1; p->mode = mode;
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     raw_transfer
// Description:  Read or write bytes of the raw partition at the path position (read-modify-write
//               for partial sectors).
//-------------------------------------------------------------------------------------------------
static int raw_transfer(struct path *p, unsigned char *data, uint32_t count, int write)
{
    uint8_t sector[512];
    uint64_t end = (uint64_t)partition_sectors * 512U;
    uint32_t done = 0;
    if (write && (!(p->mode & 2U) || partition_fat)) return -Q9_ERR_BMODE;
    if (!write && !(p->mode & 1U)) return -Q9_ERR_BMODE;
    while (done < count && p->position < end) {
        uint32_t lsn = p->position / 512U, off = p->position % 512U, n = 512U - off;
        if (n > count - done) n = count - done;
        uint32_t err = disk_read(0, &device, lsn, sector);
        if (err) return done ? (int)done : fail(err);
        if (write) {
            memcpy(sector + off, data + done, n);
            err = disk_write(0, &device, lsn, sector);
            if (err) return done ? (int)done : fail(err);
        } else {
            memcpy(data + done, sector + off, n);
        }
        done += n;
        p->position += n;
    }
    if (!done && count) return write ? -Q9_ERR_SECT : -Q9_ERR_EOF;
    return (int)done;
}

static int status(struct path *p, struct q9a_rfm_job *j)
{
    Q9RBFX_PathDesc *pd = &p->pd;
    if (j->argument == Q9A_SS_BLOCK_REPORT) {
        if (!j->data || j->count != sizeof(struct q9_block_report)) return -Q9_ERR_PARAM;
        memset(j->data, 0, j->count);
        return (int)q9a_driver_call(&config.block, Q9D_BLOCK_REPORT, (uintptr_t)j->data, j->count);
    }
    if (j->argument == RBF_SS_DSIZE) { j->value = partition_sectors; return 0; }
    if (p->raw) {
        if (j->argument == 2U) {
            uint64_t bytes = (uint64_t)partition_sectors * 512U;
            j->value = bytes > UINT32_MAX ? UINT32_MAX : (uint32_t)bytes;
            return 0;
        }
        if (j->argument == 5U) { j->value = p->position; return 0; }
        return -Q9_ERR_UNKSVC;
    }
    if (j->argument == Q9A_SS_SPACE || j->argument == Q9A_SS_SPACE_STEP ||
        j->argument == Q9A_SS_SPACE_CACHED) {
        if (j->count != sizeof(struct q9_volume_space)) return -Q9_ERR_PARAM;
        return fail(rbf_space(pd, j->data));
    }
    if (j->argument == 2U) { j->value = pd->file_size; return 0; }
    if (j->argument == 5U) { j->value = pd->file_pos; return 0; }
    if (j->argument == 6U) return pd->file_pos >= pd->file_size ? -Q9_ERR_EOF : 0;
    return -Q9_ERR_UNKSVC;
}

//-------------------------------------------------------------------------------------------------
// Function:     set_time
// Description:  Store a modification time. The classic layout keeps five bytes to the minute,
//               the OS-9000 layout seconds since 1970, or 1980 on some media.
// Parameter:    Q9RBFX_PathDesc *pd                    open file or directory
//               const struct q9a_file_time *t          new time
// Return:       uint32_t                               0 or an OS error
//-------------------------------------------------------------------------------------------------
static uint32_t set_time(Q9RBFX_PathDesc *pd, const struct q9a_file_time *t)
{
    static const uint16_t before[12] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
    uint8_t fd[Q9RBF_SEC_SIZE];
    if (t->year < 1970U || t->year > 2099U || !t->month || t->month > 12U || !t->day ||
        t->day > 31U || t->hour > 23U || t->minute > 59U || t->second > 59U) return Q9_ERR_PARAM;
    uint32_t err = sec_read(pd->com.dev, pd->fd_lsn, fd);
    if (err != Q9_ERR_OK) return err;
    if (!pd->disk_format) {
        fd[3] = (uint8_t)(t->year - 1900U);
        fd[4] = t->month;
        fd[5] = t->day;
        fd[6] = t->hour;
        fd[7] = t->minute;
        return sec_write(pd->com.dev, pd->fd_lsn, fd);
    }
    q9_rbf_volume volume = os9k_volume(pd);
    if (q9_rbf_check_descriptor(&volume, fd, sizeof(fd))) return Q9_ERR_PARAM;
    uint32_t years = t->year - 1970U;           // every fourth year is a leap year up to 2099
    uint32_t days = years * 365U + (years + 1U) / 4U + before[t->month - 1U] + t->day - 1U +
                    (t->month > 2U && !(t->year % 4U));
    uint32_t seconds = days * 86400U + t->hour * 3600U + t->minute * 60U + t->second;
    if (pd->disk_format & OS9K_TIME80) {
        if (seconds < OS9K_EPOCH_1980) return Q9_ERR_PARAM;
        seconds -= OS9K_EPOCH_1980;
    }
    q9_rbf_put32(os9k_format(pd), fd + OS9K_FD_MTIME, seconds);
    return os9k_store_fd(pd, pd->fd_lsn, fd);
}

//-------------------------------------------------------------------------------------------------
// Function:     set_attributes
// Description:  Store the permissions of a classic descriptor. It has no group bits; the type
//               of the entry stays as it is.
// Parameter:    Q9RBFX_PathDesc *pd                    open file or directory
//               uint32_t mode                          permission word (owner, group, public)
// Return:       uint32_t                               0 or an OS error
//-------------------------------------------------------------------------------------------------
static uint32_t set_attributes(Q9RBFX_PathDesc *pd, uint32_t mode)
{
    uint8_t fd[Q9RBF_SEC_SIZE];
    if (pd->disk_format) return Q9_ERR_UNKSVC;
    if (mode & ~0xC777U) return Q9_ERR_BMODE;
    uint32_t err = sec_read(pd->com.dev, pd->fd_lsn, fd);
    if (err != Q9_ERR_OK) return err;
    fd[0] = (uint8_t)((fd[0] & 0x80U) | ((mode & 0x4000U) ? 0x40U : 0U) |
                      ((mode >> 8 & 7U) << 3) | (mode & 7U));
    return sec_write(pd->com.dev, pd->fd_lsn, fd);
}

static int setstat(struct path *p, struct q9a_rfm_job *j)
{
    Q9RBFX_PathDesc *pd = &p->pd;
    if (!(config.mode & 2U)) return -Q9_ERR_WP;
    if (p->raw) return -Q9_ERR_UNKSVC;
    if (j->argument == Q9A_SS_RENAME) {
        if (j->count != sizeof(struct q9a_rename) || !(p->mode & Q9A_MODE_DIR)) return -Q9_ERR_BMODE;
        uint16_t saved = pd->com.mode;
        pd->com.mode |= MODE_WRITE;             // the open directory names the parent
        uint32_t err = rbf_setstat_param(pd, SS_RENAME, j->data);
        pd->com.mode = saved;
        return fail(err);
    }
    if (j->argument == Q9A_SS_FILE_TIME) {
        struct q9a_file_time t;
        if (j->count != sizeof(t)) return -Q9_ERR_PARAM;
        memcpy(&t, j->data, sizeof(t));
        return fail(set_time(pd, &t));
    }
    if (j->argument == Q9A_SS_ATTR) return fail(set_attributes(pd, (uint32_t)j->value));
    if (j->argument == Q9A_SS_SIZE) {
        uint8_t size[4];
        if (!(p->mode & 2U) || pd->is_dir) return -Q9_ERR_BMODE;
        q9_putle32(size, 0, j->value);
        uint32_t err = rbf_setstat_param(pd, SS_SIZE, size);
        if (!err && pd->file_pos > j->value) pd->file_pos = j->value;
        return fail(err);
    }
    return -Q9_ERR_UNKSVC;
}

static int close_path(unsigned id)
{
    if (id >= RBF_PATHS || !paths[id].used) return -Q9_ERR_BPNUM;
    paths[id].used = 0;
    return 0;
}

static int run(struct q9a_rfm_job *j)
{
    int n = locate();
    if (n) return n;
    if (j->operation == Q9R_OPEN) return open_path(j);
    if (j->operation == Q9R_CLOSE_MASK) {
        for (unsigned i = 0; i < RBF_PATHS; ++i)
            if ((j->value & (1U << i)) && paths[i].used) paths[i].used = 0;
        return 0;
    }
    if (j->operation == Q9R_REMOVE || j->operation == Q9R_MKDIR) {
        Q9RBFX_PathDesc pd;
        char name[256];
        unsigned raw;
        uint32_t err;
        if (!(config.mode & 2U)) return -Q9_ERR_WP;
        n = pathname(j->name, name, &raw);
        if (n) return n;
        if (raw) return -Q9_ERR_BPNAM;
        prepare(&pd, name, 3U, j->owner);
        if (j->operation == Q9R_MKDIR) return fail(rbf_create(&pd, 1));
        err = rbf_open(&pd, 0);
        if (err) return fail(err);
        if (!!pd.is_dir != !!(j->mode & Q9A_MODE_DIR)) return -Q9_ERR_BMODE;
        if (pd.fd_lsn == pd.dd_dir) return -Q9_ERR_PERMIT;
        for (unsigned i = 0; i < RBF_PATHS; ++i)
            if (paths[i].used && !paths[i].raw && paths[i].pd.fd_lsn == pd.fd_lsn) return -Q9_ERR_SHARE;
        if (pd.is_dir && !pd.disk_format && (err = classic_empty(&pd)) != Q9_ERR_OK) return fail(err);
        prepare(&pd, name, 3U, j->owner);
        return fail(rbf_delete(&pd));
    }
    if (j->path >= RBF_PATHS || !paths[j->path].used) return -Q9_ERR_BPNUM;
    struct path *p = &paths[j->path];
    uint32_t got, err;
    switch (j->operation) {
    case Q9R_CLOSE:
        return close_path(j->path);
    case Q9R_READ: case Q9R_READLN:
        if (p->raw) return raw_transfer(p, j->data, j->count, 0);
        if (j->operation == Q9R_READLN && p->pd.is_dir) return -Q9_ERR_BMODE;
        err = rbf_read_buf(&p->pd, j->data, j->count, j->operation == Q9R_READLN, &got);
        if (err == Q9_ERR_EOF && !got) return 0;
        return got ? (int)got : fail(err);
    case Q9R_WRITE: case Q9R_WRITLN:
        if (p->raw) return raw_transfer(p, j->data, j->count, 1);
        if (!(config.mode & 2U)) return -Q9_ERR_WP;
        if (!j->count) return 0;
        err = rbf_write_buf(&p->pd, j->data, j->count, j->operation == Q9R_WRITLN, &got);
        return got ? (int)got : err ? fail(err) : -Q9_ERR_WRITE;
    case Q9R_SEEK:
        if (p->raw) p->position = j->argument;
        else p->pd.file_pos = j->argument;
        return 0;
    case Q9R_STATUS:
        return status(p, j);
    case Q9R_DESCRIPTOR: case Q9R_INFO:
        if (p->raw || j->count > 256U) return -Q9_ERR_PARAM;
        return raw_fd(&p->pd, j->operation == Q9R_INFO ? j->argument : p->pd.fd_lsn, j->data, j->count);
    case Q9R_SETSTAT:
        return setstat(p, j);
    default:
        return -Q9_ERR_UNKSVC;
    }
}

int64_t q9a_driver_dispatch(void *data, uint64_t operation, uintptr_t a, uintptr_t b)
{
    (void)data;
    if (operation == Q9D_START) {
        if (configured || !a || b != sizeof(config)) return -1;
        const struct q9_block_manager_config *c = (const struct q9_block_manager_config *)a;
        if (c->abi != Q9_BLOCK_MANAGER_ABI || c->partition < 1U ||
            (c->partition > 4U && c->partition != Q9_BLOCK_MANAGER_VOLUME) || !c->mode || c->mode > 3U ||
            c->device[0] != '/' || !c->block.entry) return -1;
        unsigned i;
        for (i = 1; i < 33U && c->device[i]; i++)
            if ((c->device[i] < 'a' || c->device[i] > 'z') && (i == 1 || c->device[i] < '0' || c->device[i] > '9'))
                return -1;
        if (i < 2U || i == 33U) return -1;
        config = *c;
        driver = (Q9_RbfDrvDispatch){Q9_RBFDRV_MAGIC, 0, 0, disk_read, disk_write};
        device.drv_static = &driver;
        configured = 1;
        return 0;
    }
    if (operation == Q9D_FILE_JOB) {
        if (!a || b != sizeof(struct q9a_rfm_job)) return -1;
        struct q9a_rfm_job *j = (struct q9a_rfm_job *)a;
        if (j->count > 4096U || (j->count && (!j->data || j->data_size < j->count))) j->result = -Q9_ERR_PARAM;
        else j->result = run(j);
        j->done = 1;
        return 0;
    }
    return -1;
}
