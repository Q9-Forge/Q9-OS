//-------------------------------------------------------------------------------------------------
// File:         q9rbf.c
//
// Description:  RBF file manager of the Q9-System (module rbf): tree-structured disk file system
//               on top of a block driver. Entered through q9rbf_68k_entry.a as q9rbf_dispatch().
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-26| 0.10| Initial version in Q9-OS                                                 | cla
// 26-12-13| 0.11| OS-9000 volumes are refused with bad type instead of misread            | cla
//---------+-----+--------------------------------------------------------------------------+------
//
// Design:
//   - All state lives in the path descriptor and in two sector buffers per path; the module has
//     no data and is re-entrant.
//   - Disk format: identification sector, allocation map, file descriptors with segment lists,
//     32-byte directory entries (see docs/abi.md).
//   - Whole sectors go straight between driver and caller; other copies use long words.
//   - Record locks for update paths (SS_LOCK) and single-user files (QErr$Share).
//   - The option section reports PD_OFD/PD_ODFD as byte addresses (LSN * sector size), PD_NAME
//     as the last path component and PD_DCP = 32 for "."; getwd implementations read them.
//   - No multiply or divide: sector sizes are powers of two.
//   - Not yet: deadlock detection for record locks, returning unused sectors on close.

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u32;

// Memory access. QCC reads "B(name) & x" with a bare variable name as a cast of "&x"; write
// "x & B(name)" instead.
#define B(a) *(u8 *)(a)
#define W(a) *(u16 *)(a)
#define L(a) *(u32 *)(a)

// Q9 error numbers
#define Q9_ERR_BMODE    203         // bad mode
#define Q9_ERR_UNKSVC   208         // unknown service or status code
#define Q9_ERR_EOF      211         // end of file
#define Q9_ERR_NES      213         // non-existing segment
#define Q9_ERR_FNA      214         // file not accessible
#define Q9_ERR_BPNAM    215         // bad path name
#define Q9_ERR_PNNF     216         // path name not found
#define Q9_ERR_SLF      217         // segment list full
#define Q9_ERR_CEF      218         // file exists already
#define Q9_ERR_DNE      238         // directory not empty
#define Q9_ERR_UNIT     240         // bad drive number
#define Q9_ERR_WP       242         // write protected
#define Q9_ERR_FULL     248         // medium full
#define Q9_ERR_BTYP     249         // bad type (medium of another format)
#define Q9_ERR_LOCK     252         // record locked
#define Q9_ERR_SHARE    253         // file in single-user use

// Register frame of the caller
#define R_D0            0
#define R_D1            4
#define R_D2            8
#define R_D3            12
#define R_A0            32
#define R_LOW_WORD      2           // low word of a long register
#define R_LOW_BYTE      3           // low byte of a long register

// Process descriptor
#define P_ID            0           // process ID
#define P_USER          20          // group (high word) and user (low word)
#define P_SIGNAL        38          // pending signal
#define P_DIOLSN        334         // data directory: FD LSN
#define P_DIOXLSN       350         // execution directory: FD LSN

// Device table entry, module header
#define V_DRIV          0           // device table: driver module
#define V_STAT          4           // device table: static storage
#define M_EXEC          48          // module header: entry offset

// Driver entry slots and driver static storage
#define D_READ          2
#define D_WRITE         4
#define D_GETSTAT       6
#define D_SETSTAT       8
#define V_BUSY          6           // word: process using the device
#define V_LPRC          4           // word: last process that used the device
#define V_PATHS         10          // first path of the device
#define V_NDRV          46          // byte: number of drives
#define DRVBEG          54          // first drive table
#define DRVSIZE         84          // size of one drive table

// Path descriptor: header
#define PD_MOD          2           // access mode
#define PD_DEV          4           // device table entry
#define PD_CPR          8           // process that currently uses the path
#define PD_BUF          14          // sector buffer
#define PD_USER         18          // group and user of the opener
#define PD_PATHS        22          // next path of the device
#define PD_COUNT        26          // use count
// Path descriptor: RBF work area
#define PD_SMF          42          // bit 0: raw device access
#define PD_FDBUF        46          // sector buffer holding the file descriptor
#define PD_CP           50          // current byte position
#define PD_SIZ          54          // file size
#define PD_DTB          72          // drive table
#define PD_BLSN         76          // LSN in PD_BUF, LSN_NONE = none
#define PD_SHIFT        80          // byte: log2 of the sector size
#define PD_BUFSZ        82          // word: size of each buffer
#define PD_MAPLSN       84          // first sector of the allocation map
#define PD_MAPSZ        88          // word: map size in bytes
#define PD_CLUS         90          // word: sectors per cluster
#define PD_TOT          92          // sectors on the medium
#define PD_LKBEG        96          // locked byte range of this path: start
#define PD_LKEND        100         // end (exclusive); start == end: no lock
#define PD_FD           104         // FD sector (LSN) of the open file
#define PD_DFD          108         // FD sector of its directory
// Path descriptor: options
#define PD_DRV          129         // drive number
#define PD_SSIZE        148         // word: sector size, set by the driver
#define PD_ATT          181         // file attributes
#define PD_OFD          182         // FD byte address (LSN * sector size)
#define PD_ODFD         186         // directory FD byte address
#define PD_DCP          190         // position of the entry in the directory
#define PD_DVT          194         // device table entry
#define PD_SCTSIZ       200         // long: sector size
#define PD_NAME         224         // last path component, zero-terminated
#define PD_NAMELEN      32          // room for PD_NAME

#define SMF_RAW         1           // PD_SMF: raw device access
#define LSN_NONE        0xffffffff  // PD_BLSN: buffer holds no sector
#define LSN_ID          0           // identification sector
#define LOCK_TO_END     0xffffffff  // SS_LOCK: lock up to the end of the file

// Access mode bits (PD_MOD) and attribute bits (FD_ATT, PD_ATT)
#define MODE_READ       1
#define MODE_WRITE      2
#define MODE_UPDATE     3           // read and write
#define MODE_EXEC       4
#define MODE_RWE        7           // read, write, execute
#define MODE_INISIZE    0x20        // create: initial size in D2
#define MODE_SHARE      0x40        // single-user access (mode and attribute)
#define MODE_DIR        0x80        // directory access
#define ATT_DIR         0x80        // directory
#define ATT_NOT_DIR     0x7f        // all attributes except ATT_DIR
#define ATT_ALL         0x3f        // all access bits (raw device)
#define ATT_PUB_SHIFT   3           // public bits lie above the owner bits

// First long of an OS-9000 identification block (the same bytes in either byte order)
#define OS9K_SYNC       ((u32)0xADB0B0AD)

// Identification sector, file descriptor, directory entry
#define DD_TOT          0           // 3 bytes: sectors on the medium
#define DD_MAP          4           // word: map size in bytes
#define DD_BIT          6           // word: sectors per cluster
#define DD_DIR          8           // 3 bytes: FD of the root directory
#define DD_MAPLSN       100         // first map sector, 0 = default
#define DD_LSNSIZE      104         // logical sector size
#define MAPLSN_DEFAULT  1           // first map sector when DD_MAPLSN is 0
#define FD_ATT          0           // attributes
#define FD_OWN          1           // word: owner group and user
#define FD_DAT          3           // 5 bytes: date of the last change
#define FD_LNK          8           // link count
#define FD_SIZ          9           // file size
#define FD_CREAT        13          // 3 bytes: creation date
#define FD_SEG          16          // segment list
#define FD_SETSTAT_LEN  16          // SS_FD SetStat: bytes FD_OWN..FD_CREAT
#define SEG_CNT         3           // segment entry: word sector count after 3 bytes LSN
#define SEG_SIZE        5           // size of a segment entry
#define SEG_CNT_MAX     0xffff      // largest sector count of one segment
#define DIR_NAMELEN     28          // name in a directory entry
#define DIR_FD          28          // long: FD LSN of the entry
#define DIR_SZ          32          // size of a directory entry
#define DOTDOT_LEN      2           // length of ".."
#define NAME_END        0x80        // last character of a name
#define NAME_CHAR       0x7f        // character bits of a name byte
#define CASE_DIFF       32          // 'a' - 'A'
#define MAP_BIT0        0x80        // map bit of the first cluster in a byte

// Status codes
#define SS_OPT          0
#define SS_READY        1
#define SS_SIZE         2
#define SS_POS          5
#define SS_EOF          6
#define SS_DEVNM        14
#define SS_FD           15
#define SS_LOCK         17
#define SS_ATTR         28
#define SS_FDINF        32
#define SS_FREE         67          // free space in bytes
#define SS_VARSECT      68

// File manager entry numbers
#define OP_CREATE       0
#define OP_OPEN         1
#define OP_MAKDIR       2
#define OP_CHGDIR       3
#define OP_DELETE       4
#define OP_SEEK         5
#define OP_READ         6
#define OP_WRITE        7
#define OP_READLN       8
#define OP_WRITLN       9
#define OP_GETSTAT      10
#define OP_SETSTAT      11
#define OP_CLOSE        12

// Kernel register block for the q9rbf_k_* adapters: D0, D1, A0, A1, A2
#define K_D0            0
#define K_D1            1
#define K_A0            2
#define K_A1            3
#define K_A2            4

#define SIG_WAKE        1           // wake-up signal
#define SIG_DEADLY_END  32          // signals below this number (except SIG_WAKE) end a wait
#define LOCK_POLL       2           // Q$Sleep ticks while a record lock blocks
#define SECT_DEFAULT    256         // sector size when the driver reports none
#define SHIFT_DEFAULT   8           // log2 of SECT_DEFAULT
#define SHIFT_MAX       15          // largest log2 of a sector size
#define TIME_GREGORIAN  0           // Q$Time: Gregorian date and time
#define YEAR_BASE       1900        // file dates count years from here
#define DATE_SIZE       5           // YY MM DD HH MM
#define CHAR_CR         13          // line end for ReadLn and WritLn

struct rbf_ctx {
    u32 pd;
    u32 proc;
    u32 regs;
    u32 glob;
};

// q9rbf_68k_entry.a (no "extern": that would select another calling convention)
long q9rbf_drvcall(u32 routine, u32 pd, u32 stat, u32 d0, u32 d2,
                   u32 proc, u32 regs, u32 glob);
long q9rbf_k_prsnam(u32 *r);
long q9rbf_k_srqmem(u32 *r);
long q9rbf_k_srtmem(u32 *r);
long q9rbf_k_ioqu(u32 *r);
long q9rbf_k_time(u32 *r);
long q9rbf_k_sleep(u32 *r);

static void copy_bytes(u32 dst, u32 src, u32 n);
static long lock_wait(struct rbf_ctx *c, u32 beg, u32 end);
static void lock_set(struct rbf_ctx *c, u32 beg, u32 end);
static long shared_ok(struct rbf_ctx *c);

//-------------------------------------------------------------------------------------------------
// Function:     get24
// Description:  Reads a 3-byte big-endian value.
// Parameter:    u32 a                            address
// Return:       u32                              value
//-------------------------------------------------------------------------------------------------
static u32 get24(u32 a)
{
    return ((u32)B(a) << 16) | ((u32)B(a + 1) << 8) | (u32)B(a + 2);
}

//-------------------------------------------------------------------------------------------------
// Function:     drv
// Description:  Calls a driver entry with the device claimed for this process. A busy device queues
//               the caller (Q$IOQu); a signal below SIG_DEADLY_END ends the wait with that number.
// Parameter:    struct rbf_ctx *c                call context
//               int slot                         driver entry slot (D_READ, D_GETSTAT, ...)
//               u32 d0                           sector count or status code
//               u32 d2                           LSN
// Return:       long                             0, or the error number of the driver or of the
//                                               wait
//-------------------------------------------------------------------------------------------------
static long drv(struct rbf_ctx *c, int slot, u32 d0, u32 d2)
{
    u32 dev;
    u32 stat;
    u32 mod;
    u32 pid;
    u32 owner;
    u32 sig;
    u32 r[5];
    long e;

    dev = L(c->pd + PD_DEV);
    stat = L(dev + V_STAT);
    mod = L(dev + V_DRIV);
    pid = W(c->proc + P_ID);
    for (;;) {
        owner = W(stat + V_BUSY);
        if (owner == 0 || owner == pid) {
            break;
        }
        r[K_D0] = owner;
        q9rbf_k_ioqu(r);
        sig = W(c->proc + P_SIGNAL);
        if (sig != 0 && sig < SIG_DEADLY_END) {
            return (long)sig;
        }
    }
    W(stat + V_BUSY) = (u16)pid;
    W(stat + V_LPRC) = (u16)pid;
    e = q9rbf_drvcall(mod + W(mod + L(mod + M_EXEC) + slot), c->pd, stat,
                      d0, d2, c->proc, c->regs, c->glob);
    W(stat + V_BUSY) = 0;
    if (e < 0) {
        return e & 0xffff;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     read_sector
// Description:  Reads one logical sector into a buffer of the path. The data buffer remembers its
//               LSN, so repeated reads of the same sector do not reach the driver.
// Parameter:    struct rbf_ctx *c                call context
//               u32 buf                          buffer (value of PD_BUF or PD_FDBUF)
//               u32 lsn                          sector
// Return:       long                             0 or the error number
//-------------------------------------------------------------------------------------------------
static long read_sector(struct rbf_ctx *c, u32 buf, u32 lsn)
{
    u32 data;
    long e;

    data = L(c->pd + PD_BUF);
    if (buf == data && L(c->pd + PD_BLSN) == lsn) {
        return 0;
    }
    L(c->pd + PD_BUF) = buf;
    e = drv(c, D_READ, 1, lsn);
    L(c->pd + PD_BUF) = data;
    if (buf == data) {
        L(c->pd + PD_BLSN) = (e == 0) ? lsn : LSN_NONE;
    }
    return e;
}

//-------------------------------------------------------------------------------------------------
// Function:     file_lsn
// Description:  Translates a sector index of the open file into an LSN.
// Parameter:    struct rbf_ctx *c                call context
//               u32 idx                          sector number within the file
// Return:       u32                              LSN, or 0 if the index lies behind the segment
//                                               list
//-------------------------------------------------------------------------------------------------
static u32 file_lsn(struct rbf_ctx *c, u32 idx)
{
    u32 fd;
    u32 seg;
    u32 end;
    u32 n;

    if ((B(c->pd + PD_SMF) & SMF_RAW) != 0) {
        return idx;
    }
    fd = L(c->pd + PD_FDBUF);
    end = fd + W(c->pd + PD_BUFSZ);
    for (seg = fd + FD_SEG; seg + SEG_SIZE <= end; seg = seg + SEG_SIZE) {
        n = W(seg + SEG_CNT);
        if (n == 0) {
            break;
        }
        if (idx < n) {
            return get24(seg) + idx;
        }
        idx = idx - n;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     load_fd
// Description:  Reads a file descriptor into the FD buffer and takes over its size and attributes.
// Parameter:    struct rbf_ctx *c                call context
//               u32 lsn                          sector of the file descriptor
// Return:       long                             0 or the error number
//-------------------------------------------------------------------------------------------------
static long load_fd(struct rbf_ctx *c, u32 lsn)
{
    u32 fd;
    long e;

    fd = L(c->pd + PD_FDBUF);
    e = read_sector(c, fd, lsn);
    if (e != 0) {
        return e;
    }
    L(c->pd + PD_FD) = lsn;
    L(c->pd + PD_OFD) = lsn << B(c->pd + PD_SHIFT);
    L(c->pd + PD_SIZ) = L(fd + FD_SIZ);
    B(c->pd + PD_ATT) = B(fd + FD_ATT);
    L(c->pd + PD_CP) = 0;
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     name_eq
// Description:  Compares a path component with a directory entry name, ignoring case.
// Parameter:    u32 ent                          directory entry (name ends with NAME_END)
//               u32 name                         component
//               u32 len                          its length
// Return:       int                              1 if equal, else 0
//-------------------------------------------------------------------------------------------------
static int name_eq(u32 ent, u32 name, u32 len)
{
    u32 i;
    u32 a;
    u32 b;
    u32 last;

    for (i = 0; i < len; i = i + 1) {
        if (i >= DIR_NAMELEN) {
            return 0;
        }
        a = B(ent + i);
        last = a & NAME_END;
        a = a & NAME_CHAR;
        b = B(name + i);
        if (a >= 'a' && a <= 'z') {
            a = a - CASE_DIFF;
        }
        if (b >= 'a' && b <= 'z') {
            b = b - CASE_DIFF;
        }
        if (a != b) {
            return 0;
        }
        if (last != 0) {
            return (i + 1 == len) ? 1 : 0;
        }
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     find_entry
// Description:  Looks a name up in the directory whose FD is loaded. Leaves the directory FD in the
//               FD buffer.
// Parameter:    struct rbf_ctx *c                call context
//               u32 name                         component
//               u32 len                          its length
//               u32 *lsn                         receives the FD LSN of the entry
//               u32 *pos                         receives the byte offset of the entry
// Return:       long                             0, Q9_ERR_PNNF if not found, or a read error
//-------------------------------------------------------------------------------------------------
static long find_entry(struct rbf_ctx *c, u32 name, u32 len, u32 *lsn, u32 *pos)
{
    u32 size;
    u32 cp;
    u32 shift;
    u32 ssz;
    u32 sect;
    u32 buf;
    u32 off;
    u32 ent;
    long e;

    size = L(c->pd + PD_SIZ);
    shift = B(c->pd + PD_SHIFT);
    ssz = (u32)1 << shift;
    buf = L(c->pd + PD_BUF);
    for (cp = 0; cp < size; cp = cp + ssz) {
        sect = file_lsn(c, cp >> shift);
        if (sect == 0) {
            break;
        }
        e = read_sector(c, buf, sect);
        if (e != 0) {
            return e;
        }
        for (off = 0; off < ssz && cp + off < size; off = off + DIR_SZ) {
            ent = buf + off;
            if (B(ent) != 0 && name_eq(ent, name, len) != 0) {
                *lsn = L(ent + DIR_FD);
                *pos = cp + off;
                return 0;
            }
        }
    }
    return Q9_ERR_PNNF;
}

//-------------------------------------------------------------------------------------------------
// Function:     may_access
// Description:  Checks an access mode against the attributes of the loaded FD. Group 0 may do
//               everything. The owner check compares the FD owner word with group and user of the
//               process byte by byte; this pairing is an assumption.
// Parameter:    struct rbf_ctx *c                call context
//               u32 mode                         requested bits (MODE_READ, MODE_WRITE, MODE_EXEC)
// Return:       int                              1 if allowed, else 0
//-------------------------------------------------------------------------------------------------
static int may_access(struct rbf_ctx *c, u32 mode)
{
    u32 fd;
    u32 att;
    u32 user;
    u32 own;

    mode = mode & MODE_RWE;
    user = L(c->proc + P_USER);
    if ((user >> 16) == 0) {
        return 1;
    }
    fd = L(c->pd + PD_FDBUF);
    att = B(fd + FD_ATT);
    own = ((u32)B(fd + FD_OWN) << 8) | B(fd + FD_OWN + 1);
    if (own == ((((user >> 16) & 0xff) << 8) | (user & 0xff))) {
        return ((att & mode) == mode) ? 1 : 0;
    }
    return (((att >> ATT_PUB_SHIFT) & mode) == mode) ? 1 : 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     setup
// Description:  Allocates the two sector buffers, finds the sector size and reads the
//               identification sector. An OS-9000 volume is refused (Q9_ERR_BTYP).
// Parameter:    struct rbf_ctx *c                call context
//               u32 *root                        receives the FD LSN of the root directory
// Return:       long                             0 or the error number
//-------------------------------------------------------------------------------------------------
static long setup(struct rbf_ctx *c, u32 *root)
{
    u32 pd;
    u32 dev;
    u32 stat;
    u32 ssz;
    u32 shift;
    u32 r[5];
    long e;

    pd = c->pd;
    L(pd + PD_BUF) = 0;
    L(pd + PD_FDBUF) = 0;
    L(pd + PD_BLSN) = LSN_NONE;
    B(pd + PD_SMF) = 0;
    dev = L(pd + PD_DEV);
    stat = L(dev + V_STAT);
    L(pd + PD_DVT) = dev;
    if (B(stat + V_NDRV) != 0 && B(pd + PD_DRV) >= B(stat + V_NDRV)) {
        return Q9_ERR_UNIT;
    }
    // drive table: DRVBEG + drive * DRVSIZE
    ssz = 0;
    for (shift = 0; shift < B(pd + PD_DRV); shift = shift + 1) {
        ssz = ssz + DRVSIZE;
    }
    L(pd + PD_DTB) = stat + DRVBEG + ssz;

    // sector size from the driver, else SECT_DEFAULT
    W(pd + PD_SSIZE) = 0;
    e = drv(c, D_GETSTAT, SS_VARSECT, 0);
    ssz = W(pd + PD_SSIZE);
    if (e != 0 || ssz == 0) {
        ssz = SECT_DEFAULT;
    }
    shift = SHIFT_DEFAULT;
    while (((u32)1 << shift) < ssz && shift < SHIFT_MAX) {
        shift = shift + 1;
    }
    ssz = (u32)1 << shift;
    B(pd + PD_SHIFT) = (u8)shift;
    W(pd + PD_BUFSZ) = (u16)ssz;
    L(pd + PD_SCTSIZ) = ssz;

    r[K_D0] = ssz;
    e = q9rbf_k_srqmem(r);
    if (e != 0) {
        return e;
    }
    L(pd + PD_BUF) = r[K_A2];
    r[K_D0] = ssz;
    e = q9rbf_k_srqmem(r);
    if (e != 0) {
        return e;
    }
    L(pd + PD_FDBUF) = r[K_A2];

    e = read_sector(c, L(pd + PD_BUF), LSN_ID);
    if (e != 0) {
        return e;
    }
    ssz = L(pd + PD_BUF);
    // OS-9000 volumes have another layout; the 32-bit file manager (rbf_common) reads them
    if (L(ssz) == OS9K_SYNC) {
        return Q9_ERR_BTYP;
    }
    *root = get24(ssz + DD_DIR);
    L(pd + PD_TOT) = get24(ssz + DD_TOT);
    W(pd + PD_MAPSZ) = W(ssz + DD_MAP);
    W(pd + PD_CLUS) = (W(ssz + DD_BIT) == 0) ? 1 : W(ssz + DD_BIT);
    L(pd + PD_MAPLSN) = (L(ssz + DD_MAPLSN) == 0) ? MAPLSN_DEFAULT : L(ssz + DD_MAPLSN);
    if ((B(pd + PD_SMF) & SMF_RAW) == 0 && *root == 0) {
        return Q9_ERR_FNA;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     free_bufs
// Description:  Gives the sector buffers of the path back.
// Parameter:    struct rbf_ctx *c                call context
// Return:       -
//-------------------------------------------------------------------------------------------------
static void free_bufs(struct rbf_ctx *c)
{
    u32 r[5];
    u32 sz;

    sz = W(c->pd + PD_BUFSZ);
    if (L(c->pd + PD_BUF) != 0) {
        r[K_D0] = sz;
        r[K_A2] = L(c->pd + PD_BUF);
        q9rbf_k_srtmem(r);
        L(c->pd + PD_BUF) = 0;
    }
    if (L(c->pd + PD_FDBUF) != 0) {
        r[K_D0] = sz;
        r[K_A2] = L(c->pd + PD_FDBUF);
        q9rbf_k_srtmem(r);
        L(c->pd + PD_FDBUF) = 0;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     namech
// Description:  Tells whether a character may appear in a file name.
// Parameter:    u32 ch                           character
// Return:       int                              1 if allowed, else 0
//-------------------------------------------------------------------------------------------------
static int namech(u32 ch)
{
    if (ch >= 'a' && ch <= 'z') {
        return 1;
    }
    if (ch >= 'A' && ch <= 'Z') {
        return 1;
    }
    if (ch >= '0' && ch <= '9') {
        return 1;
    }
    return (ch == '_' || ch == '.' || ch == '$') ? 1 : 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     walk
// Description:  Walks the path name at A0 of the caller down the directory tree. "/dev/..." starts
//               at the root (the device name is skipped, "/dev@" selects raw access); otherwise at
//               the data directory or, in execute mode, at the execution directory of the process.
//               A component of n dots goes n-1 levels up through the ".." entries.
// Parameter:    struct rbf_ctx *c                call context
//               u32 root                         FD LSN of the root directory
//               u32 *end                         receives the address behind the path name
// Return:       long                             0 with the FD of the target loaded (PD_FD, PD_DFD,
//                                               PD_DCP set), or the error number
//-------------------------------------------------------------------------------------------------
static long walk2(struct rbf_ctx *c, u32 root, u32 *end, u32 *last, u32 *lastlen);

static long walk(struct rbf_ctx *c, u32 root, u32 *end)
{
    return walk2(c, root, end, 0, 0);
}

//-------------------------------------------------------------------------------------------------
// Function:     set_dir
// Description:  Records the directory FD and the entry position of the open file, privately as LSN
//               and in the option section as byte address (getwd implementations read it).
// Parameter:    struct rbf_ctx *c                call context
//               u32 lsn                          FD LSN of the directory
//               u32 pos                          byte offset of the entry
// Return:       -
//-------------------------------------------------------------------------------------------------
static void set_dir(struct rbf_ctx *c, u32 lsn, u32 pos)
{
    L(c->pd + PD_DFD) = lsn;
    L(c->pd + PD_ODFD) = lsn << B(c->pd + PD_SHIFT);
    L(c->pd + PD_DCP) = pos;
}

//-------------------------------------------------------------------------------------------------
// Function:     set_name
// Description:  Copies the last path component into the option section.
// Parameter:    struct rbf_ctx *c                call context
//               u32 p                            component
//               u32 len                          its length
// Return:       -
//-------------------------------------------------------------------------------------------------
static void set_name(struct rbf_ctx *c, u32 p, u32 len)
{
    u32 i;

    for (i = 0; i < len && i < PD_NAMELEN - 1; i = i + 1) {
        B(c->pd + PD_NAME + i) = (u8)(B(p + i) & NAME_CHAR);
    }
    B(c->pd + PD_NAME + i) = 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     walk2
// Description:  As walk; with last != 0 it stops in the directory that should hold the final
//               component and returns that component instead of looking it up (create and makdir).
// Parameter:    struct rbf_ctx *c                call context
//               u32 root                         FD LSN of the root directory
//               u32 *end                         receives the address behind the path name
//               u32 *last                        receives the final component; 0: look it up
//               u32 *lastlen                     receives its length
// Return:       long                             0 or the error number
//-------------------------------------------------------------------------------------------------
static long walk2(struct rbf_ctx *c, u32 root, u32 *end, u32 *last, u32 *lastlen)
{
    u32 pd;
    u32 p;
    u32 r[5];
    u32 lsn;
    u32 parent;
    u32 pos;
    u32 len;
    u32 i;
    int first;
    long e;

    pd = c->pd;
    p = L(c->regs + R_A0);
    first = 0;
    if (B(p) == '/') {
        r[K_A0] = p;
        if (q9rbf_k_prsnam(r) != 0) {   // device name
            return Q9_ERR_BPNAM;
        }
        p = r[K_A1];
        if (B(p) == '@') {
            B(pd + PD_SMF) = (u8)(B(pd + PD_SMF) | SMF_RAW);
            *end = p + 1;
            return 0;
        }
        lsn = root;
    } else {
        first = 1;
        if ((B(pd + PD_MOD) & MODE_EXEC) != 0) {
            lsn = L(c->proc + P_DIOXLSN);
        } else {
            lsn = L(c->proc + P_DIOLSN);
        }
        if (lsn == 0) {
            lsn = root;
        }
    }
    e = load_fd(c, lsn);
    if (e != 0) {
        return e;
    }
    set_dir(c, lsn, 0);
    B(pd + PD_NAME) = 0;

    for (;;) {
        if (first == 0) {
            if (B(p) != '/') {
                break;
            }
            p = p + 1;
        }
        len = 0;
        while (B(p + len) == '.') {
            len = len + 1;
        }
        if (len == 0 || namech(B(p + len)) != 0) {
            // ordinary name
            r[K_A0] = p;
            if (q9rbf_k_prsnam(r) != 0) {
                if (first != 0) {
                    return Q9_ERR_BPNAM;
                }
                break;                  // trailing "/"
            }
            p = r[K_A0];
            len = r[K_D1] & 0xffff;
            if ((B(pd + PD_ATT) & ATT_DIR) == 0) {
                return Q9_ERR_PNNF;
            }
            set_name(c, p, len);
            if (last != 0 && B(p + len) != '/') {
                *last = p;
                *lastlen = len;
                *end = p + len;
                return 0;
            }
            parent = L(pd + PD_FD);
            e = find_entry(c, p, len, &lsn, &pos);
            if (e != 0) {
                return e;
            }
            e = load_fd(c, lsn);
            if (e != 0) {
                return e;
            }
            set_dir(c, parent, pos);
        } else {
            set_name(c, p, len);
            if (len == 1) {
                // ".": its own second entry (getwd implementations read it)
                set_dir(c, L(pd + PD_FD), DIR_SZ);
            }
            // ".", "..", "...": stay or go up len-1 levels
            for (i = 1; i < len; i = i + 1) {
                if ((B(pd + PD_ATT) & ATT_DIR) == 0) {
                    return Q9_ERR_PNNF;
                }
                parent = L(pd + PD_FD);
                e = find_entry(c, p, DOTDOT_LEN, &lsn, &pos);
                if (e != 0) {
                    return e;
                }
                e = load_fd(c, lsn);
                if (e != 0) {
                    return e;
                }
                set_dir(c, parent, pos);
            }
        }
        p = p + len;
        first = 0;
    }
    if (last != 0) {
        return Q9_ERR_BPNAM;            // no final name to create
    }
    *end = p;
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     write_sector
// Description:  Writes one sector from a buffer of the path and keeps the LSN tag of the data
//               buffer consistent.
// Parameter:    struct rbf_ctx *c                call context
//               u32 buf                          buffer (value of PD_BUF or PD_FDBUF)
//               u32 lsn                          sector
// Return:       long                             0 or the error number
//-------------------------------------------------------------------------------------------------
static long write_sector(struct rbf_ctx *c, u32 buf, u32 lsn)
{
    u32 data;
    long e;

    data = L(c->pd + PD_BUF);
    L(c->pd + PD_BUF) = buf;
    e = drv(c, D_WRITE, 1, lsn);
    L(c->pd + PD_BUF) = data;
    if (buf == data) {
        L(c->pd + PD_BLSN) = (e == 0) ? lsn : LSN_NONE;
    } else if (L(c->pd + PD_BLSN) == lsn) {
        L(c->pd + PD_BLSN) = LSN_NONE;
    }
    return e;
}

//-------------------------------------------------------------------------------------------------
// Function:     zero
// Description:  Clears n bytes.
// Parameter:    u32 a                            address
//               u32 n                            number of bytes
// Return:       -
//-------------------------------------------------------------------------------------------------
static void zero(u32 a, u32 n)
{
    while (n != 0) {
        B(a) = 0;
        a = a + 1;
        n = n - 1;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     clusters
// Description:  Number of clusters on the medium that the allocation map covers.
// Parameter:    struct rbf_ctx *c                call context
// Return:       u32                              number of clusters
//-------------------------------------------------------------------------------------------------
static u32 clusters(struct rbf_ctx *c)
{
    u32 n;
    u32 tot;
    u32 clus;
    u32 k;

    n = (u32)W(c->pd + PD_MAPSZ) << 3;
    tot = L(c->pd + PD_TOT);
    clus = W(c->pd + PD_CLUS);
    k = 0;
    while (tot >= clus && k < n) {
        tot = tot - clus;
        k = k + 1;
    }
    return k;
}

//-------------------------------------------------------------------------------------------------
// Function:     map_bit
// Description:  Reads, sets or clears the map bit of one cluster. Works through the data buffer, so
//               a run of calls stays within one cached sector; a changed sector is written at once.
// Parameter:    struct rbf_ctx *c                call context
//               u32 cl                           cluster
//               long val                         -1 read, 0 clear, 1 set
// Return:       long                             bit value 0 or 1, or -(error number)
//-------------------------------------------------------------------------------------------------
static long map_bit(struct rbf_ctx *c, u32 cl, long val)
{
    u32 shift;
    u32 byte;
    u32 lsn;
    u32 buf;
    u32 adr;
    u32 bit;
    long e;

    shift = B(c->pd + PD_SHIFT);
    byte = cl >> 3;
    lsn = L(c->pd + PD_MAPLSN) + (byte >> shift);
    buf = L(c->pd + PD_BUF);
    e = read_sector(c, buf, lsn);
    if (e != 0) {
        return -e;
    }
    adr = buf + (byte & (((u32)1 << shift) - 1));
    bit = (u32)MAP_BIT0 >> (cl & 7);
    if (val < 0) {
        return ((bit & B(adr)) != 0) ? 1 : 0;
    }
    if (val != 0) {
        B(adr) = (u8)(bit | B(adr));
    } else {
        B(adr) = (u8)(~bit & B(adr));
    }
    e = write_sector(c, buf, lsn);
    if (e != 0) {
        return -e;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     map_alloc
// Description:  Allocates a run of free clusters: first fit for the full run, otherwise the longest
//               run found.
// Parameter:    struct rbf_ctx *c                call context
//               u32 want                         clusters wanted
//               u32 *first                       receives the first cluster
//               u32 *got                         receives the number of clusters
// Return:       long                             0, Q9_ERR_FULL if no cluster is free, or a disk
//                                               error
//-------------------------------------------------------------------------------------------------
static long map_alloc(struct rbf_ctx *c, u32 want, u32 *first, u32 *got)
{
    u32 n;
    u32 cl;
    u32 run;
    u32 start;
    u32 best;
    u32 bestlen;
    u32 i;
    long b;

    n = clusters(c);
    run = 0;
    start = 0;
    best = 0;
    bestlen = 0;
    for (cl = 0; cl < n; cl = cl + 1) {
        b = map_bit(c, cl, -1);
        if (b < 0) {
            return -b;
        }
        if (b != 0) {
            run = 0;
            continue;
        }
        if (run == 0) {
            start = cl;
        }
        run = run + 1;
        if (run > bestlen) {
            best = start;
            bestlen = run;
        }
        if (run >= want) {
            break;
        }
    }
    if (bestlen == 0) {
        return Q9_ERR_FULL;
    }
    if (bestlen > want) {
        bestlen = want;
    }
    for (i = 0; i < bestlen; i = i + 1) {
        b = map_bit(c, best + i, 1);
        if (b < 0) {
            return -b;
        }
    }
    *first = best;
    *got = bestlen;
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     map_free
// Description:  Marks the clusters of a sector run as free.
// Parameter:    struct rbf_ctx *c                call context
//               u32 lsn                          first sector
//               u32 count                        number of sectors
// Return:       long                             0 or the error number
//-------------------------------------------------------------------------------------------------
static long map_free(struct rbf_ctx *c, u32 lsn, u32 count)
{
    u32 clus;
    u32 cl;
    u32 k;
    long b;

    clus = W(c->pd + PD_CLUS);
    cl = 0;
    while (lsn >= clus) {
        lsn = lsn - clus;
        cl = cl + 1;
    }
    while (count != 0) {
        b = map_bit(c, cl, 0);
        if (b < 0) {
            return -b;
        }
        cl = cl + 1;
        k = (count > clus) ? clus : count;
        count = count - k;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     cl_lsn
// Description:  First LSN of a cluster.
// Parameter:    struct rbf_ctx *c                call context
//               u32 cl                           cluster
// Return:       u32                              LSN
//-------------------------------------------------------------------------------------------------
static u32 cl_lsn(struct rbf_ctx *c, u32 cl)
{
    u32 clus;
    u32 lsn;

    clus = W(c->pd + PD_CLUS);
    lsn = 0;
    while (cl != 0) {
        lsn = lsn + clus;
        cl = cl - 1;
    }
    return lsn;
}

//-------------------------------------------------------------------------------------------------
// Function:     put24
// Description:  Stores a 3-byte big-endian value.
// Parameter:    u32 a                            address
//               u32 v                            value
// Return:       -
//-------------------------------------------------------------------------------------------------
static void put24(u32 a, u32 v)
{
    B(a) = (u8)(v >> 16);
    B(a + 1) = (u8)(v >> 8);
    B(a + 2) = (u8)v;
}

//-------------------------------------------------------------------------------------------------
// Function:     ensure
// Description:  Makes sure the loaded file has at least need bytes allocated. Grows the last
//               segment in place when the new run follows it. The FD is changed in the buffer; the
//               caller writes it.
// Parameter:    struct rbf_ctx *c                call context
//               u32 need                         bytes needed
// Return:       long                             0 or the error number (Q9_ERR_SLF if the segment
//                                               list is full)
//-------------------------------------------------------------------------------------------------
static long ensure(struct rbf_ctx *c, u32 need)
{
    u32 fd;
    u32 end;
    u32 seg;
    u32 lastseg;
    u32 have;
    u32 shift;
    u32 clus;
    u32 want;
    u32 first;
    u32 got;
    u32 lsn;
    u32 cnt;
    long e;

    fd = L(c->pd + PD_FDBUF);
    end = fd + W(c->pd + PD_BUFSZ);
    shift = B(c->pd + PD_SHIFT);
    clus = W(c->pd + PD_CLUS);
    for (;;) {
        have = 0;
        lastseg = 0;
        for (seg = fd + FD_SEG; seg + SEG_SIZE <= end && W(seg + SEG_CNT) != 0;
             seg = seg + SEG_SIZE) {
            have = have + W(seg + SEG_CNT);
            lastseg = seg;
        }
        if ((have << shift) >= need) {
            return 0;
        }
        want = ((need - (have << shift)) + ((u32)1 << shift) - 1) >> shift;
        cnt = 0;
        while (want > cnt) {
            cnt = cnt + clus;           // round to clusters
        }
        want = 0;
        while (cnt != 0) {
            cnt = cnt - clus;
            want = want + 1;
        }
        e = map_alloc(c, want, &first, &got);
        if (e != 0) {
            return e;
        }
        lsn = cl_lsn(c, first);
        cnt = cl_lsn(c, got);
        if (lastseg != 0 && get24(lastseg) + W(lastseg + SEG_CNT) == lsn &&
            (u32)W(lastseg + SEG_CNT) + cnt <= SEG_CNT_MAX) {
            W(lastseg + SEG_CNT) = (u16)(W(lastseg + SEG_CNT) + cnt);
        } else if (seg + SEG_SIZE <= end) {
            put24(seg, lsn);
            W(seg + SEG_CNT) = (u16)cnt;
        } else {
            map_free(c, lsn, cnt);
            return Q9_ERR_SLF;
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     now
// Description:  Stores the current date and time as YY MM DD HH MM (year - YEAR_BASE).
// Parameter:    u32 dst                          destination, DATE_SIZE bytes
// Return:       -
//-------------------------------------------------------------------------------------------------
static void now(u32 dst)
{
    u32 r[5];
    u32 y;

    r[K_D0] = TIME_GREGORIAN;
    if (q9rbf_k_time(r) != 0) {
        zero(dst, DATE_SIZE);
        return;
    }
    y = (r[K_D1] >> 16) & 0xffff;
    B(dst) = (u8)((y >= YEAR_BASE) ? y - YEAR_BASE : y);
    B(dst + 1) = (u8)(r[K_D1] >> 8);
    B(dst + 2) = (u8)r[K_D1];
    B(dst + 3) = (u8)(r[K_D0] >> 16);
    B(dst + 4) = (u8)(r[K_D0] >> 8);
}

//-------------------------------------------------------------------------------------------------
// Function:     save_fd
// Description:  Writes the FD buffer back, with the current size.
// Parameter:    struct rbf_ctx *c                call context
// Return:       long                             0 or the error number
//-------------------------------------------------------------------------------------------------
static long save_fd(struct rbf_ctx *c)
{
    u32 fd;

    fd = L(c->pd + PD_FDBUF);
    L(fd + FD_SIZ) = L(c->pd + PD_SIZ);
    return write_sector(c, fd, L(c->pd + PD_FD));
}

//-------------------------------------------------------------------------------------------------
// Function:     do_write
// Description:  Q$Write and Q$WritLn: D1 bytes from A0 of the caller at the current position.
//               Partial sectors are read first; the file grows as needed and the FD is written at
//               the end of the call. D1 of the caller receives the number of bytes written.
// Parameter:    struct rbf_ctx *c                call context
//               int line                         1: stop after a carriage return
// Return:       long                             0 or the error number
//-------------------------------------------------------------------------------------------------
static long do_write(struct rbf_ctx *c, int line)
{
    u32 pd;
    u32 want;
    u32 done;
    u32 src;
    u32 cp;
    u32 shift;
    u32 mask;
    u32 off;
    u32 n;
    u32 lsn;
    u32 buf;
    u32 ch;
    u32 raw;
    long e;

    pd = c->pd;
    want = L(c->regs + R_D1);
    src = L(c->regs + R_A0);
    cp = L(pd + PD_CP);
    shift = B(pd + PD_SHIFT);
    mask = ((u32)1 << shift) - 1;
    buf = L(pd + PD_BUF);
    raw = B(pd + PD_SMF) & SMF_RAW;
    done = 0;
    L(c->regs + R_D1) = 0;
    if (line != 0) {
        for (n = 0; n < want; n = n + 1) {
            if (B(src + n) == CHAR_CR) {
                want = n + 1;
                break;
            }
        }
    }
    if (want == 0) {
        return 0;
    }
    e = lock_wait(c, cp, cp + want);
    if (e != 0) {
        return e;
    }
    lock_set(c, 0, 0);
    if (raw != 0) {
        if (cp + want > L(pd + PD_SIZ)) {
            return Q9_ERR_FULL;
        }
    } else {
        e = ensure(c, cp + want);
        if (e != 0) {
            return e;
        }
    }
    e = 0;
    while (done < want) {
        lsn = file_lsn(c, cp >> shift);
        if (lsn == 0 && raw == 0) {
            e = Q9_ERR_NES;
            break;
        }
        off = cp & mask;
        n = mask + 1 - off;
        if (n > want - done) {
            n = want - done;
        }
        if (n == mask + 1) {
            // whole sector: the driver writes straight from the caller
            if (L(pd + PD_BLSN) == lsn) {
                L(pd + PD_BLSN) = LSN_NONE;
            }
            L(pd + PD_BUF) = src + done;
            e = drv(c, D_WRITE, 1, lsn);
            L(pd + PD_BUF) = buf;
            if (e != 0) {
                break;
            }
            done = done + n;
            cp = cp + n;
            if (cp > L(pd + PD_SIZ)) {
                L(pd + PD_SIZ) = cp;
            }
            continue;
        }
        if (n != mask + 1) {
            if ((cp & ~mask) < L(pd + PD_SIZ)) {
                e = read_sector(c, buf, lsn);
                if (e != 0) {
                    break;
                }
            } else {
                zero(buf, mask + 1);
            }
        }
        copy_bytes(buf + off, src + done, n);
        e = write_sector(c, buf, lsn);
        if (e != 0) {
            break;
        }
        done = done + n;
        cp = cp + n;
        if (cp > L(pd + PD_SIZ)) {
            L(pd + PD_SIZ) = cp;
        }
    }
    L(pd + PD_CP) = cp;
    L(c->regs + R_D1) = done;
    if (raw == 0) {
        now(L(pd + PD_FDBUF) + FD_DAT);
        if (save_fd(c) != 0 && e == 0) {
            e = Q9_ERR_WP;
        }
    }
    return e;
}

//-------------------------------------------------------------------------------------------------
// Function:     add_entry
// Description:  Enters a name into the loaded directory. Leaves the directory FD loaded.
// Parameter:    struct rbf_ctx *c                call context
//               u32 name                         component
//               u32 len                          its length
//               u32 fdlsn                        FD LSN of the new file
//               u32 *pos                         receives the byte offset of the entry
// Return:       long                             0 or the error number
//-------------------------------------------------------------------------------------------------
static long add_entry(struct rbf_ctx *c, u32 name, u32 len, u32 fdlsn, u32 *pos)
{
    u32 pd;
    u32 size;
    u32 cp;
    u32 shift;
    u32 mask;
    u32 buf;
    u32 lsn;
    u32 ent;
    u32 i;
    long e;

    pd = c->pd;
    size = L(pd + PD_SIZ);
    shift = B(pd + PD_SHIFT);
    mask = ((u32)1 << shift) - 1;
    buf = L(pd + PD_BUF);
    for (cp = 0; cp < size; cp = cp + DIR_SZ) {
        lsn = file_lsn(c, cp >> shift);
        if (lsn == 0) {
            return Q9_ERR_NES;
        }
        e = read_sector(c, buf, lsn);
        if (e != 0) {
            return e;
        }
        if (B(buf + (cp & mask)) == 0) {
            break;
        }
    }
    if (cp >= size) {
        e = ensure(c, size + DIR_SZ);
        if (e != 0) {
            return e;
        }
        L(pd + PD_SIZ) = size + DIR_SZ;
        e = save_fd(c);
        if (e != 0) {
            return e;
        }
        lsn = file_lsn(c, cp >> shift);
        if ((cp & mask) == 0) {
            zero(buf, mask + 1);
        } else {
            e = read_sector(c, buf, lsn);
            if (e != 0) {
                return e;
            }
        }
    }
    ent = buf + (cp & mask);
    zero(ent, DIR_SZ);
    for (i = 0; i < len && i < DIR_NAMELEN; i = i + 1) {
        B(ent + i) = B(name + i);
    }
    B(ent + i - 1) = (u8)(B(ent + i - 1) | NAME_END);
    L(ent + DIR_FD) = fdlsn;
    *pos = cp;
    return write_sector(c, buf, lsn);
}

//-------------------------------------------------------------------------------------------------
// Function:     new_file
// Description:  Creates a file or directory below the path at A0 of the caller.
// Parameter:    struct rbf_ctx *c                call context
//               u32 root                         FD LSN of the root directory
//               u32 att                          attributes
//               u32 *end                         receives the address behind the path name
// Return:       long                             0 with the new FD loaded, or the error number
//-------------------------------------------------------------------------------------------------
static long new_file(struct rbf_ctx *c, u32 root, u32 att, u32 *end)
{
    u32 pd;
    u32 name;
    u32 len;
    u32 lsn;
    u32 pos;
    u32 dirlsn;
    u32 first;
    u32 got;
    u32 fdlsn;
    u32 fd;
    u32 user;
    long e;

    pd = c->pd;
    e = walk2(c, root, end, &name, &len);
    if (e != 0) {
        return e;
    }
    if (may_access(c, MODE_WRITE) == 0) {
        return Q9_ERR_FNA;
    }
    e = find_entry(c, name, len, &lsn, &pos);
    if (e == 0) {
        return Q9_ERR_CEF;
    }
    if (e != Q9_ERR_PNNF) {
        return e;
    }
    dirlsn = L(pd + PD_FD);
    e = map_alloc(c, 1, &first, &got);
    if (e != 0) {
        return e;
    }
    fdlsn = cl_lsn(c, first);
    e = add_entry(c, name, len, fdlsn, &pos);
    if (e != 0) {
        map_free(c, fdlsn, 1);
        return e;
    }
    fd = L(pd + PD_FDBUF);
    zero(fd, W(pd + PD_BUFSZ));
    user = L(c->proc + P_USER);
    B(fd + FD_ATT) = (u8)att;
    B(fd + FD_OWN) = (u8)(user >> 16);
    B(fd + FD_OWN + 1) = (u8)user;
    now(fd + FD_DAT);
    B(fd + FD_LNK) = 1;
    B(fd + FD_CREAT) = B(fd + FD_DAT);
    B(fd + FD_CREAT + 1) = B(fd + FD_DAT + 1);
    B(fd + FD_CREAT + 2) = B(fd + FD_DAT + 2);
    if (W(pd + PD_CLUS) > 1) {
        // rest of the FD cluster becomes the first data segment
        put24(fd + FD_SEG, fdlsn + 1);
        W(fd + FD_SEG + SEG_CNT) = (u16)(W(pd + PD_CLUS) - 1);
    }
    L(pd + PD_FD) = fdlsn;
    L(pd + PD_OFD) = fdlsn << B(pd + PD_SHIFT);
    set_dir(c, dirlsn, pos);
    L(pd + PD_SIZ) = 0;
    L(pd + PD_CP) = 0;
    B(pd + PD_ATT) = (u8)att;
    return save_fd(c);
}

//-------------------------------------------------------------------------------------------------
// Function:     do_makdir
// Description:  Q$MakDir: new directory with ".." and "." entries. One-shot call: the buffers are
//               freed here.
// Parameter:    struct rbf_ctx *c                call context
// Return:       long                             0 or the error number
//-------------------------------------------------------------------------------------------------
static long do_makdir(struct rbf_ctx *c)
{
    u32 pd;
    u32 root;
    u32 end;
    u32 att;
    u32 buf;
    long e;

    pd = c->pd;
    att = (B(c->regs + R_D1 + R_LOW_BYTE) | ATT_DIR) & 0xff;
    e = setup(c, &root);
    if (e == 0) {
        e = new_file(c, root, att, &end);
    }
    if (e == 0) {
        e = ensure(c, (DIR_SZ + DIR_SZ));
    }
    if (e == 0) {
        buf = L(pd + PD_BUF);
        zero(buf, W(pd + PD_BUFSZ));
        B(buf) = '.';
        B(buf + 1) = '.' | NAME_END;
        L(buf + DIR_FD) = L(pd + PD_DFD);
        B(buf + DIR_SZ) = '.' | NAME_END;
        L(buf + DIR_SZ + DIR_FD) = L(pd + PD_FD);
        e = write_sector(c, buf, file_lsn(c, 0));
    }
    if (e == 0) {
        L(pd + PD_SIZ) = (DIR_SZ + DIR_SZ);
        e = save_fd(c);
    }
    if (e == 0) {
        L(c->regs + R_A0) = end;
    }
    free_bufs(c);
    return e;
}

//-------------------------------------------------------------------------------------------------
// Function:     do_delete
// Description:  Q$Delete: removes a name and frees the file when its last link goes. A directory
//               must be empty (only "." and ".."). One-shot call: the buffers are freed here.
// Parameter:    struct rbf_ctx *c                call context
// Return:       long                             0 or the error number
//-------------------------------------------------------------------------------------------------
static long do_delete(struct rbf_ctx *c)
{
    u32 pd;
    u32 root;
    u32 end;
    u32 fd;
    u32 seg;
    u32 lim;
    u32 lsn;
    u32 buf;
    u32 shift;
    u32 dcp;
    long e;

    pd = c->pd;
    e = setup(c, &root);
    if (e == 0) {
        e = walk(c, root, &end);
    }
    if (e == 0 && (B(pd + PD_SMF) & SMF_RAW) != 0) {
        e = Q9_ERR_BPNAM;
    }
    if (e == 0 && may_access(c, MODE_WRITE) == 0) {
        e = Q9_ERR_FNA;
    }
    if (e == 0 && (B(pd + PD_ATT) & ATT_DIR) != 0 && L(pd + PD_SIZ) > (DIR_SZ + DIR_SZ)) {
        e = Q9_ERR_DNE;
    }
    if (e == 0 && L(pd + PD_FD) == root) {
        e = Q9_ERR_FNA;
    }
    if (e == 0) {
        fd = L(pd + PD_FDBUF);
        if (B(fd + FD_LNK) > 1) {
            B(fd + FD_LNK) = (u8)(B(fd + FD_LNK) - 1);
            e = save_fd(c);
        } else {
            lim = fd + W(pd + PD_BUFSZ);
            for (seg = fd + FD_SEG; seg + SEG_SIZE <= lim && W(seg + SEG_CNT) != 0;
                 seg = seg + SEG_SIZE) {
                map_free(c, get24(seg), W(seg + SEG_CNT));
            }
            map_free(c, L(pd + PD_FD), 1);
        }
    }
    if (e == 0) {
        // clear the entry in the parent directory
        dcp = L(pd + PD_DCP);
        e = load_fd(c, L(pd + PD_DFD));
        if (e == 0) {
            shift = B(pd + PD_SHIFT);
            lsn = file_lsn(c, dcp >> shift);
            buf = L(pd + PD_BUF);
            e = read_sector(c, buf, lsn);
            if (e == 0) {
                B(buf + (dcp & (((u32)1 << shift) - 1))) = 0;
                e = write_sector(c, buf, lsn);
            }
        }
    }
    if (e == 0) {
        L(c->regs + R_A0) = end;
    }
    free_bufs(c);
    return e;
}

//-------------------------------------------------------------------------------------------------
// Function:     do_setstat
// Description:  Q$SetStt: record lock, file size, attributes, FD fields; other codes go to the
//               driver.
// Parameter:    struct rbf_ctx *c                call context
// Return:       long                             0 or the error number
//-------------------------------------------------------------------------------------------------
static long do_setstat(struct rbf_ctx *c)
{
    u32 pd;
    u32 code;
    u32 fd;
    u32 src;
    u32 i;
    u32 n;
    long e;

    pd = c->pd;
    code = W(c->regs + R_D1 + R_LOW_WORD);
    if (code == SS_OPT) {
        return 0;
    }
    if (code == SS_LOCK) {
        // D2 = length from the position, 0 = release, LOCK_TO_END = to the end
        n = L(c->regs + R_D2);
        if (n == 0) {
            lock_set(c, 0, 0);
            return 0;
        }
        i = L(pd + PD_CP);
        n = (n == LOCK_TO_END || i + n < i) ? LOCK_TO_END : i + n;
        e = lock_wait(c, i, n);
        if (e != 0) {
            return e;
        }
        lock_set(c, i, n);
        return 0;
    }
    if ((B(pd + PD_SMF) & SMF_RAW) == 0 && (code == SS_SIZE || code == SS_ATTR || code == SS_FD)) {
        fd = L(pd + PD_FDBUF);
        if (code == SS_SIZE) {
            if ((B(pd + PD_MOD) & MODE_WRITE) == 0) {
                return Q9_ERR_BMODE;
            }
            e = ensure(c, L(c->regs + R_D2));
            if (e != 0) {
                return e;
            }
            L(pd + PD_SIZ) = L(c->regs + R_D2);
        } else if (code == SS_ATTR) {
            if ((L(c->proc + P_USER) >> 16) != 0 && may_access(c, MODE_WRITE) == 0) {
                return Q9_ERR_FNA;
            }
            B(fd + FD_ATT) = (u8)(B(c->regs + R_D2 + R_LOW_BYTE) | (B(fd + FD_ATT) & ATT_DIR));
            B(pd + PD_ATT) = B(fd + FD_ATT);
        } else {
            // owner (super user only), dates
            src = L(c->regs + R_A0);
            n = FD_SETSTAT_LEN;         // the SetStat form has no count
            for (i = FD_OWN; i < n; i = i + 1) {
                if (i >= FD_LNK && i < FD_CREAT) {
                    continue;           // link count and size stay
                }
                if (i < FD_DAT && (L(c->proc + P_USER) >> 16) != 0) {
                    continue;
                }
                B(fd + i) = B(src + i);
            }
        }
        return save_fd(c);
    }
    return drv(c, D_SETSTAT, code, 0);
}

//-------------------------------------------------------------------------------------------------
// Function:     do_open
// Description:  Q$Open and Q$Create.
// Parameter:    struct rbf_ctx *c                call context
//               int create                       1 for Q$Create
// Return:       long                             0 or the error number
//-------------------------------------------------------------------------------------------------
static long do_open(struct rbf_ctx *c, int create)
{
    u32 pd;
    u32 root;
    u32 end;
    u32 mode;
    u32 att;
    long e;

    pd = c->pd;
    mode = B(pd + PD_MOD);
    L(pd + PD_LKBEG) = 0;
    L(pd + PD_LKEND) = 0;
    e = setup(c, &root);
    if (e == 0 && create != 0) {
        e = new_file(c, root, B(c->regs + R_D1 + R_LOW_BYTE) & ATT_NOT_DIR, &end);
        if (e == 0 && (mode & MODE_INISIZE) != 0) {
            // initial size requested in D2
            e = ensure(c, L(c->regs + R_D2));
            if (e == 0) {
                e = save_fd(c);
            }
        }
    } else if (e == 0) {
        e = walk(c, root, &end);
        if (e == 0 && (B(pd + PD_SMF) & SMF_RAW) != 0) {
            if ((mode & MODE_WRITE) != 0 && (L(c->proc + P_USER) >> 16) != 0) {
                e = Q9_ERR_FNA;
            } else {
                L(pd + PD_SIZ) = get24(L(pd + PD_BUF) + DD_TOT) << B(pd + PD_SHIFT);
                L(pd + PD_CP) = 0;
                B(pd + PD_ATT) = ATT_ALL;
                L(pd + PD_FD) = 0;
                L(pd + PD_OFD) = 0;
            }
        } else if (e == 0) {
            att = B(pd + PD_ATT);
            if ((mode & MODE_DIR) != 0 && (att & ATT_DIR) == 0) {
                e = Q9_ERR_FNA;
            } else if ((mode & MODE_DIR) == 0 && (att & ATT_DIR) != 0) {
                e = Q9_ERR_FNA;
            } else if (may_access(c, mode) == 0) {
                // a directory may be opened for update (rename rewrites its entry) when the
                // attributes allow writing; group 0 always
                e = Q9_ERR_FNA;
            } else {
                e = shared_ok(c);
            }
        }
    }
    if (e != 0) {
        free_bufs(c);
        return e;
    }
    L(c->regs + R_A0) = end;
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     do_chgdir
// Description:  Q$ChgDir: sets the data and/or the execution directory.
// Parameter:    struct rbf_ctx *c                call context
// Return:       long                             0 or the error number
//-------------------------------------------------------------------------------------------------
static long do_chgdir(struct rbf_ctx *c)
{
    u32 pd;
    u32 root;
    u32 end;
    u32 mode;
    long e;

    pd = c->pd;
    mode = B(pd + PD_MOD);
    e = setup(c, &root);
    if (e == 0) {
        e = walk(c, root, &end);
    }
    if (e == 0 && (B(pd + PD_ATT) & ATT_DIR) == 0) {
        e = Q9_ERR_FNA;
    }
    if (e == 0) {
        if ((mode & MODE_UPDATE) != 0) {
            L(c->proc + P_DIOLSN) = L(pd + PD_FD);
        }
        if ((mode & MODE_EXEC) != 0) {
            L(c->proc + P_DIOXLSN) = L(pd + PD_FD);
        }
        L(c->regs + R_A0) = end;
    }
    free_bufs(c);
    return e;
}

//-------------------------------------------------------------------------------------------------
// Function:     lock_wait
// Description:  Waits until no other path of the same file holds a lock that overlaps [beg, end).
//               Only paths opened for update take locks. A blocked process polls every LOCK_POLL
//               ticks; there is no deadlock detection yet.
// Parameter:    struct rbf_ctx *c                call context
//               u32 beg                          first byte
//               u32 end                          byte behind the range
// Return:       long                             0, or the deadly signal that ended the wait
//-------------------------------------------------------------------------------------------------
static long lock_wait(struct rbf_ctx *c, u32 beg, u32 end)
{
    u32 p;
    u32 fd;
    u32 r[5];
    u32 sig;
    int busy;

    fd = L(c->pd + PD_FD);
    for (;;) {
        busy = 0;
        p = L(L(L(c->pd + PD_DEV) + V_STAT) + V_PATHS);
        for (; p != 0; p = L(p + PD_PATHS)) {
            if (p == c->pd || L(p + PD_FD) != fd || L(p + PD_LKBEG) == L(p + PD_LKEND)) {
                continue;
            }
            if (L(p + PD_LKBEG) < end && beg < L(p + PD_LKEND)) {
                busy = 1;
                break;
            }
        }
        if (busy == 0) {
            return 0;
        }
        r[K_D0] = LOCK_POLL;
        q9rbf_k_sleep(r);
        sig = W(c->proc + P_SIGNAL);
        if (sig != 0 && sig != SIG_WAKE && sig < SIG_DEADLY_END) {
            return (long)sig;
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     lock_set
// Description:  Records the lock range of this path (update mode only).
// Parameter:    struct rbf_ctx *c                call context
//               u32 beg                          first byte
//               u32 end                          byte behind the range
// Return:       -
//-------------------------------------------------------------------------------------------------
static void lock_set(struct rbf_ctx *c, u32 beg, u32 end)
{
    if ((B(c->pd + PD_MOD) & MODE_UPDATE) != MODE_UPDATE) {
        beg = 0;
        end = 0;
    }
    L(c->pd + PD_LKBEG) = beg;
    L(c->pd + PD_LKEND) = end;
}

//-------------------------------------------------------------------------------------------------
// Function:     shared_ok
// Description:  Checks single-user access when a file is opened.
// Parameter:    struct rbf_ctx *c                call context
// Return:       long                             0, or Q9_ERR_SHARE if the file is open elsewhere
//                                               and this open or the file asks for single-user
//                                               access (MODE_SHARE in mode or attributes)
//-------------------------------------------------------------------------------------------------
static long shared_ok(struct rbf_ctx *c)
{
    u32 p;
    u32 fd;
    u32 single;

    fd = L(c->pd + PD_FD);
    single = (B(c->pd + PD_MOD) | B(c->pd + PD_ATT)) & MODE_SHARE;
    p = L(L(L(c->pd + PD_DEV) + V_STAT) + V_PATHS);
    for (; p != 0; p = L(p + PD_PATHS)) {
        if (p == c->pd || L(p + PD_FD) != fd || W(p + PD_COUNT) == 0) {
            continue;
        }
        if (single != 0 || (MODE_SHARE & B(p + PD_MOD)) != 0) {
            return Q9_ERR_SHARE;
        }
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     copy_bytes
// Description:  Copies n bytes; uses long words when both addresses allow it.
// Parameter:    u32 dst                          destination
//               u32 src                          source
//               u32 n                            number of bytes
// Return:       -
//-------------------------------------------------------------------------------------------------
static void copy_bytes(u32 dst, u32 src, u32 n)
{
    u32 end;

    end = dst + n;
    if (((dst | src) & 3) == 0) {
        while (dst + 4 <= end) {
            L(dst) = L(src);
            dst = dst + 4;
            src = src + 4;
        }
    }
    while (dst < end) {
        B(dst) = B(src);
        dst = dst + 1;
        src = src + 1;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     do_read
// Description:  Q$Read and Q$ReadLn. D1 of the caller receives the number of bytes read.
// Parameter:    struct rbf_ctx *c                call context
//               int line                         1: stop after a carriage return
// Return:       long                             0 or the error number; Q9_ERR_EOF if nothing was
//                                               left
//-------------------------------------------------------------------------------------------------
static long do_read(struct rbf_ctx *c, int line)
{
    u32 pd;
    u32 want;
    u32 done;
    u32 dst;
    u32 cp;
    u32 size;
    u32 shift;
    u32 mask;
    u32 off;
    u32 n;
    u32 lsn;
    u32 buf;
    u32 ch;
    long e;

    pd = c->pd;
    want = L(c->regs + R_D1);
    dst = L(c->regs + R_A0);
    cp = L(pd + PD_CP);
    size = L(pd + PD_SIZ);
    shift = B(pd + PD_SHIFT);
    mask = ((u32)1 << shift) - 1;
    buf = L(pd + PD_BUF);
    done = 0;
    L(c->regs + R_D1) = 0;
    if (want == 0) {
        return 0;
    }
    if (cp >= size) {
        return Q9_ERR_EOF;
    }
    e = lock_wait(c, cp, cp + want);
    if (e != 0) {
        return e;
    }
    lock_set(c, cp, cp + want);
    while (done < want && cp < size) {
        lsn = file_lsn(c, cp >> shift);
        if (lsn == 0 && (B(pd + PD_SMF) & SMF_RAW) == 0) {
            break;
        }
        off = cp & mask;
        n = mask + 1 - off;
        if (n > want - done) {
            n = want - done;
        }
        if (n > size - cp) {
            n = size - cp;
        }
        if (line == 0 && off == 0 && n == mask + 1 && lsn != L(pd + PD_BLSN)) {
            // whole sector: the driver reads straight into the caller
            L(pd + PD_BUF) = dst + done;
            e = drv(c, D_READ, 1, lsn);
            L(pd + PD_BUF) = buf;
            if (e != 0) {
                L(pd + PD_CP) = cp;
                L(c->regs + R_D1) = done;
                return e;
            }
            done = done + n;
            cp = cp + n;
            continue;
        }
        e = read_sector(c, buf, lsn);
        if (e != 0) {
            L(pd + PD_CP) = cp;
            L(c->regs + R_D1) = done;
            return e;
        }
        if (line == 0) {
            copy_bytes(dst + done, buf + off, n);
            done = done + n;
            cp = cp + n;
            continue;
        }
        while (n != 0) {
            ch = B(buf + off);
            B(dst + done) = (u8)ch;
            done = done + 1;
            off = off + 1;
            cp = cp + 1;
            n = n - 1;
            if (line != 0 && ch == CHAR_CR) {
                L(pd + PD_CP) = cp;
                L(c->regs + R_D1) = done;
                return 0;
            }
        }
    }
    L(pd + PD_CP) = cp;
    L(c->regs + R_D1) = done;
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     copy_sector
// Description:  Copies up to D2.w bytes of a buffer to the caller at A0 (GetStat SS_FD and
//               SS_FDINF; D1 holds the status code).
// Parameter:    struct rbf_ctx *c                call context
//               u32 src                          buffer
// Return:       -
//-------------------------------------------------------------------------------------------------
static void copy_sector(struct rbf_ctx *c, u32 src)
{
    u32 n;
    u32 i;
    u32 dst;

    n = W(c->regs + R_D2 + R_LOW_WORD); // D2.w = byte count
    if (n > W(c->pd + PD_BUFSZ)) {
        n = W(c->pd + PD_BUFSZ);
    }
    dst = L(c->regs + R_A0);
    for (i = 0; i < n; i = i + 1) {
        B(dst + i) = B(src + i);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     do_getstat
// Description:  Q$GetStt. SS_OPT and SS_DEVNM were answered by the I/O manager already.
// Parameter:    struct rbf_ctx *c                call context
// Return:       long                             0 or the error number
//-------------------------------------------------------------------------------------------------
static long do_getstat(struct rbf_ctx *c)
{
    u32 pd;
    u32 code;
    u32 n;
    u32 cl;
    u32 free;
    long b;
    long e;

    pd = c->pd;
    code = W(c->regs + R_D1 + R_LOW_WORD);
    if (code == SS_OPT || code == SS_DEVNM || code == SS_READY) {
        return 0;
    }
    if (code == SS_SIZE) {
        L(c->regs + R_D2) = L(pd + PD_SIZ);
        return 0;
    }
    if (code == SS_POS) {
        L(c->regs + R_D2) = L(pd + PD_CP);
        return 0;
    }
    if (code == SS_EOF) {
        if (L(pd + PD_CP) >= L(pd + PD_SIZ)) {
            return Q9_ERR_EOF;
        }
        L(c->regs + R_D1) = 0;
        return 0;
    }
    if (code == SS_FD) {
        copy_sector(c, L(pd + PD_FDBUF));
        return 0;
    }
    if (code == SS_FREE) {
        // D0.l = free bytes: clear map bits times cluster size
        n = clusters(c);
        free = 0;
        for (cl = 0; cl < n; cl = cl + 1) {
            b = map_bit(c, cl, -1);
            if (b < 0) {
                return -b;
            }
            if (b == 0) {
                free = free + 1;
            }
        }
        // times sectors per cluster (a power of two; no multiply)
        n = W(pd + PD_CLUS);
        while (n > 1) {
            free = free << 1;
            n = n >> 1;
        }
        cl = B(pd + PD_SHIFT);
        L(c->regs + R_D0) = free << cl;
        return 0;
    }
    if (code == SS_FDINF) {
        e = read_sector(c, L(pd + PD_BUF), L(c->regs + R_D3)); // D3.l = FD LSN
        if (e != 0) {
            return e;
        }
        copy_sector(c, L(pd + PD_BUF));
        return 0;
    }
    return drv(c, D_GETSTAT, code, 0);
}

//-------------------------------------------------------------------------------------------------
// Function:     q9rbf_dispatch
// Description:  File manager entry, called from q9rbf_68k_entry.a.
// Parameter:    long op                          entry number (OP_*)
//               u32 pd                           path descriptor
//               u32 proc                         process descriptor of the caller
//               u32 regs                         register frame of the caller
//               u32 glob                         system globals
// Return:       long                             0 or the error number for the caller
//-------------------------------------------------------------------------------------------------
long q9rbf_dispatch(long op, u32 pd, u32 proc, u32 regs, u32 glob)
{
    struct rbf_ctx ctx;
    u32 cp;

    ctx.pd = pd;
    ctx.proc = proc;
    ctx.regs = regs;
    ctx.glob = glob;

    if (op == OP_OPEN) {
        return do_open(&ctx, 0);
    }
    if (op == OP_CREATE) {
        return do_open(&ctx, 1);
    }
    if (op == OP_CHGDIR) {
        return do_chgdir(&ctx);
    }
    if (op == OP_READ) {
        return do_read(&ctx, 0);
    }
    if (op == OP_READLN) {
        return do_read(&ctx, 1);
    }
    if (op == OP_SEEK) {
        cp = L(regs + R_D1);
        L(pd + PD_CP) = cp;
        return 0;
    }
    if (op == OP_GETSTAT) {
        return do_getstat(&ctx);
    }
    if (op == OP_SETSTAT) {
        return do_setstat(&ctx);
    }
    if (op == OP_WRITE) {
        return do_write(&ctx, 0);
    }
    if (op == OP_WRITLN) {
        return do_write(&ctx, 1);
    }
    if (op == OP_MAKDIR) {
        return do_makdir(&ctx);
    }
    if (op == OP_DELETE) {
        return do_delete(&ctx);
    }
    if (op == OP_CLOSE) {
        lock_set(&ctx, 0, 0);
        if (W(pd + PD_COUNT) == 0) {
            free_bufs(&ctx);
        }
        return 0;
    }
    return Q9_ERR_UNKSVC;
}
