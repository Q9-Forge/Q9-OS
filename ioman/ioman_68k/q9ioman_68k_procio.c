//-------------------------------------------------------------------------------------------------
// File:         q9ioman_68k_procio.c
//
// Description:  Services of the 68k I/O manager that work on a process and its directories:
//               relative path names (data or execution directory of the caller), Q$ChgDir and
//               Q$Load. The start of the system process (console, directories) is in
//               q9ioman_68k_entry.a and uses these services. The directories are kept in the
//               process descriptor: the device table entry here, the directory position in the
//               file manager's part of the same block.
// Owner:        cla / afoe
// Version:      0.12
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-26| 0.10| Initial version                                                          | cla
// 26-11-26| 0.11| System start moved to the entry (service calls)                          | cla
// 26-11-26| 0.12| Q$Load always uses the execution directory                               | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9ioman_68k.h"
#include "q9ioman_68k_pathdesc.h"
#include "q9ioman_68k_procio.h"

#define PIO_SG_CURPROC     0x4cUL   // system globals: current process descriptor
#define PIO_PD_DATA_DEV    0x148UL  // process descriptor: device of the data directory
#define PIO_PD_EXEC_DEV    0x158UL  // process descriptor: device of the execution directory
#define PIO_PD_PATHS       0x168UL  // process descriptor: path table (words)
#define PIO_MODE_READ      0x01U    // access mode: read
#define PIO_MODE_WRITE     0x02U    // access mode: write
#define PIO_MODE_UPDATE    0x03U    // access mode: read and write
#define PIO_MODE_EXEC      0x04U    // access mode: execution directory
#define PIO_MODE_BITS      0x07U    // access mode bits that select a directory
#define PIO_MOD_SYNC       0x4afcU  // module header: sync word
#define PIO_MOD_SIZE       4UL      // module header: offset of the module size
#define PIO_MOD_NAME       0x0cUL   // module header: offset of the name offset
#define PIO_MOD_HEAD       8        // bytes read first: sync, revision, size
#define PIO_MOD_MIN        0x30UL   // smallest module (header with parity)
#define PIO_NAME_MAX       64       // longest device or path name built here
#define PIO_FRAME_SIZE     72       // register frame (Q9IOMAN_R_SIZE; QCC needs a decimal size)

//-------------------------------------------------------------------------------------------------
// Function:     pio_get32 / pio_set32 / pio_get16 / pio_set16
// Description:  Big-endian access to kernel structures and frames.
// Parameter:    Q9IOMAN_Addr at                  address
//               Q9IOMAN_u32 value                value to store (set functions)
// Return:       value read / void
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_u32 pio_get32(Q9IOMAN_Addr at)
{
    const unsigned char *b = (const unsigned char *)at;

    return ((Q9IOMAN_u32)b[0] << 24) | ((Q9IOMAN_u32)b[1] << 16) |
           ((Q9IOMAN_u32)b[2] << 8) | (Q9IOMAN_u32)b[3];
}

static void pio_set32(Q9IOMAN_Addr at, Q9IOMAN_u32 value)
{
    unsigned char *b = (unsigned char *)at;

    b[0] = (unsigned char)(value >> 24);
    b[1] = (unsigned char)(value >> 16);
    b[2] = (unsigned char)(value >> 8);
    b[3] = (unsigned char)value;
}

static Q9IOMAN_u16 pio_get16(Q9IOMAN_Addr at)
{
    const unsigned char *b = (const unsigned char *)at;

    return (Q9IOMAN_u16)(((Q9IOMAN_u16)b[0] << 8) | b[1]);
}

static void pio_set16(Q9IOMAN_Addr at, Q9IOMAN_u16 value)
{
    unsigned char *b = (unsigned char *)at;

    b[0] = (unsigned char)(value >> 8);
    b[1] = (unsigned char)value;
}

//-------------------------------------------------------------------------------------------------
// Function:     pio_current
// Description:  Process descriptor of the calling process.
// Parameter:    -
// Return:       Q9IOMAN_Addr                     process descriptor, 0 if none
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_Addr pio_current(void)
{
    return (Q9IOMAN_Addr)pio_get32(PIO_SG_CURPROC);
}

//-------------------------------------------------------------------------------------------------
// Function:     pio_use_device
// Description:  Adds a user to a device that is already attached.
// Parameter:    Q9IOMAN_DevEntry *dev            device table entry
// Return:       int                              1 on success, 0 if the entry is not usable
//-------------------------------------------------------------------------------------------------
static int pio_use_device(Q9IOMAN_DevEntry *dev)
{
    if (dev == 0 || dev->state != Q9IOMAN_DEV_READY || dev->users == 0xffffU)
        return 0;
    dev->users = (Q9IOMAN_u16)(dev->users + 1);
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     pio_valid_device
// Description:  Checks that an address taken from a process descriptor is an attached entry of
//               the device table.
// Parameter:    Q9IOMAN_DevPathTable *table      path table with the device table
//               Q9IOMAN_Addr address             candidate entry
// Return:       Q9IOMAN_DevEntry *               the entry, or 0
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_DevEntry *pio_valid_device(Q9IOMAN_DevPathTable *table, Q9IOMAN_Addr address)
{
    Q9IOMAN_u16 i;
    Q9IOMAN_DevEntry *devs;
    Q9IOMAN_DevEntry *e;

    if (address == 0)
        return 0;
    devs = table->devices;
    for (i = 0; i < table->device_count; ++i) {
        e = &devs[i];
        if ((Q9IOMAN_Addr)e == address)
            return e->state == Q9IOMAN_DEV_READY ? e : 0;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     pio_name_device
// Description:  Attaches the device of an absolute name ("/dev/...") or takes the directory
//               device of the process for a relative one (execution directory if the mode has
//               the execution bit, else data directory). Either way the caller owns one user.
// Parameter:    Q9IOMAN_DevPathTable *table      path table
//               const char *name                 path name
//               Q9IOMAN_u16 mode                 access mode
//               Q9IOMAN_Addr frame               caller's register frame
//               Q9IOMAN_DevEntry **dev           receives the device
//               Q9IOMAN_u16 *error               receives the Q9 error number
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK or the failure status
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_Status pio_name_device(Q9IOMAN_DevPathTable *table, const char *name,
                                      Q9IOMAN_u16 mode, Q9IOMAN_Addr frame,
                                      Q9IOMAN_DevEntry **dev, Q9IOMAN_u16 *error)
{
    Q9IOMAN_Addr proc;
    Q9IOMAN_u32 at;

    *dev = 0;
    if (name == 0) {
        *error = Q9_ERR_BPNAM;
        return Q9IOMAN_E_INVALID_ARGUMENT;
    }
    if (*name == '/')
        return q9ioman_68k_attach(table->devices, table->device_count, name + 1, mode, frame,
                                  dev, error);
    proc = pio_current();
    if (proc == 0) {
        *error = Q9_ERR_PNNF;
        return Q9IOMAN_E_NOT_FOUND;
    }
    at = (mode & PIO_MODE_EXEC) != 0 ? PIO_PD_EXEC_DEV : PIO_PD_DATA_DEV;
    *dev = pio_valid_device(table, (Q9IOMAN_Addr)pio_get32(proc + at));
    if (*dev == 0 || !pio_use_device(*dev)) {
        *dev = 0;
        *error = Q9_ERR_PNNF;
        return Q9IOMAN_E_NOT_FOUND;
    }
    *error = 0;
    return Q9IOMAN_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_name_open
// Description:  Q$Open and Q$Create on a file manager path, absolute or relative.
// Parameter:    Q9IOMAN_DevPathTable *table      path table
//               const char *name                 path name
//               Q9IOMAN_u16 mode                 access mode
//               int create                       nonzero: create
//               Q9IOMAN_Addr frame               caller's register frame
//               const Q9IOMAN_Caller *caller     calling process
//               Q9IOMAN_u16 *path                receives the system path number
//               Q9IOMAN_u16 *error               receives the Q9 error number
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK or the failure status
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_68k_name_open(Q9IOMAN_DevPathTable *table, const char *name,
                                     Q9IOMAN_u16 mode, int create, Q9IOMAN_Addr frame,
                                     const Q9IOMAN_Caller *caller, Q9IOMAN_u16 *path,
                                     Q9IOMAN_u16 *error)
{
    Q9IOMAN_DevEntry *dev;
    Q9IOMAN_Status status;

    status = pio_name_device(table, name, mode, frame, &dev, error);
    if (status != Q9IOMAN_OK)
        return status;
    return q9ioman_68k_devpath_run(table, dev, mode,
                                   create ? Q9IOMAN_FM_CREATE : Q9IOMAN_FM_OPEN, frame, caller,
                                   path, error);
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_name_service
// Description:  Q$MakDir and Q$Delete: a name entry of the file manager without an open path.
// Parameter:    Q9IOMAN_DevPathTable *table      path table
//               Q9IOMAN_u16 fm_index             Q9IOMAN_FM_MAKDIR or Q9IOMAN_FM_DELETE
//               Q9IOMAN_Addr frame               caller's register frame (D0 mode, A0 name)
//               const Q9IOMAN_Caller *caller     calling process
//               Q9IOMAN_u16 *error               receives the Q9 error number
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK or the failure status
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_68k_name_service(Q9IOMAN_DevPathTable *table, Q9IOMAN_u16 fm_index,
                                        Q9IOMAN_Addr frame, const Q9IOMAN_Caller *caller,
                                        Q9IOMAN_u16 *error)
{
    Q9IOMAN_DevEntry *dev;
    Q9IOMAN_Status status;
    Q9IOMAN_u16 mode;
    Q9IOMAN_u16 ignored;

    mode = (Q9IOMAN_u16)(pio_get32(frame + Q9IOMAN_R_D0) & 0xffUL);
    status = pio_name_device(table, (const char *)(Q9IOMAN_Addr)pio_get32(frame + Q9IOMAN_R_A0),
                             mode, frame, &dev, error);
    if (status != Q9IOMAN_OK)
        return status;
    status = q9ioman_68k_devpath_run(table, dev, mode, fm_index, frame, caller, 0, error);
    if (status == Q9IOMAN_OK)
        q9ioman_68k_detach(table->devices, table->device_count, dev, frame, &ignored);
    return status;
}

//-------------------------------------------------------------------------------------------------
// Function:     pio_set_dir
// Description:  Enters a device as data or execution directory of a process. The process keeps
//               the user it is handed. The user of the old directory is not given back: a
//               child process gets a copy of the directory fields without a user of its own,
//               so counting down here could end a device that is still in use.
// Parameter:    Q9IOMAN_Addr proc                process descriptor
//               Q9IOMAN_u32 at                   PIO_PD_DATA_DEV or PIO_PD_EXEC_DEV
//               Q9IOMAN_DevEntry *dev            new directory device
// Return:       void
//-------------------------------------------------------------------------------------------------
static void pio_set_dir(Q9IOMAN_Addr proc, Q9IOMAN_u32 at, Q9IOMAN_DevEntry *dev)
{
    pio_set32(proc + at, (Q9IOMAN_u32)(Q9IOMAN_Addr)dev);
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_chgdir
// Description:  Q$ChgDir: the file manager checks the directory and records its position in
//               the process descriptor; the I/O manager records the device. Mode bits read or
//               write select the data directory, the execution bit the execution directory.
// Parameter:    Q9IOMAN_DevPathTable *table      path table
//               Q9IOMAN_Addr frame               caller's register frame (D0 mode, A0 name)
//               const Q9IOMAN_Caller *caller     calling process
//               Q9IOMAN_u16 *error               receives the Q9 error number
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK or the failure status
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_68k_chgdir(Q9IOMAN_DevPathTable *table, Q9IOMAN_Addr frame,
                                  const Q9IOMAN_Caller *caller, Q9IOMAN_u16 *error)
{
    Q9IOMAN_DevEntry *dev;
    Q9IOMAN_Status status;
    Q9IOMAN_Addr proc;
    Q9IOMAN_u16 mode;
    int data;
    int exec;

    mode = (Q9IOMAN_u16)(pio_get32(frame + Q9IOMAN_R_D0) & PIO_MODE_BITS);
    if (mode == 0)
        mode = PIO_MODE_UPDATE;
    data = (mode & PIO_MODE_UPDATE) != 0;
    exec = (mode & PIO_MODE_EXEC) != 0;
    proc = pio_current();
    if (proc == 0) {
        *error = Q9_ERR_PNNF;
        return Q9IOMAN_E_NOT_FOUND;
    }
    status = pio_name_device(table, (const char *)(Q9IOMAN_Addr)pio_get32(frame + Q9IOMAN_R_A0),
                             mode, frame, &dev, error);
    if (status != Q9IOMAN_OK)
        return status;
    status = q9ioman_68k_devpath_run(table, dev, mode, Q9IOMAN_FM_CHGDIR, frame, caller, 0,
                                     error);
    if (status != Q9IOMAN_OK)
        return status;
    // The run kept one user of dev; both directories need one each.
    if (data && exec && !pio_use_device(dev))
        exec = 0;
    if (data)
        pio_set_dir(proc, PIO_PD_DATA_DEV, dev);
    if (exec)
        pio_set_dir(proc, PIO_PD_EXEC_DEV, dev);
    *error = 0;
    return Q9IOMAN_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     pio_read
// Description:  Reads from an open path with a private register frame.
// Parameter:    Q9IOMAN_DevPathTable *table      path table
//               Q9IOMAN_u16 path                 system path number
//               Q9IOMAN_Addr buffer              target
//               Q9IOMAN_u32 count                bytes wanted
//               const Q9IOMAN_Caller *caller     calling process
//               Q9IOMAN_u32 *got                 receives the bytes read
//               Q9IOMAN_u16 *error               receives the Q9 error number
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK or the failure status
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_Status pio_read(Q9IOMAN_DevPathTable *table, Q9IOMAN_u16 path,
                               Q9IOMAN_Addr buffer, Q9IOMAN_u32 count,
                               const Q9IOMAN_Caller *caller, Q9IOMAN_u32 *got,
                               Q9IOMAN_u16 *error)
{
    unsigned char frame[PIO_FRAME_SIZE];
    Q9IOMAN_u16 i;
    Q9IOMAN_Status status;

    for (i = 0; i < PIO_FRAME_SIZE; ++i)
        frame[i] = 0;
    pio_set32((Q9IOMAN_Addr)frame + Q9IOMAN_R_D0, path);
    pio_set32((Q9IOMAN_Addr)frame + Q9IOMAN_R_D1, count);
    pio_set32((Q9IOMAN_Addr)frame + Q9IOMAN_R_A0, (Q9IOMAN_u32)buffer);
    status = q9ioman_68k_devpath_call(table, path, Q9_IO_READ, (Q9IOMAN_Addr)frame, caller,
                                      error);
    *got = status == Q9IOMAN_OK ? pio_get32((Q9IOMAN_Addr)frame + Q9IOMAN_R_D1) : 0;
    return status;
}

//-------------------------------------------------------------------------------------------------
// Function:     pio_load_module
// Description:  Reads the next module of a file into its own block of system memory and
//               enters it into the module directory.
// Parameter:    Q9IOMAN_DevPathTable *table      path table
//               Q9IOMAN_u16 path                 open file
//               const Q9IOMAN_Caller *caller     calling process
//               Q9IOMAN_Addr *module             receives the module, 0 at the end of the file
//               Q9IOMAN_u16 *error               receives the Q9 error number
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK (also at the end) or the failure
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_Status pio_load_module(Q9IOMAN_DevPathTable *table, Q9IOMAN_u16 path,
                                      const Q9IOMAN_Caller *caller, Q9IOMAN_Addr *module,
                                      Q9IOMAN_u16 *error)
{
    unsigned char head[PIO_MOD_HEAD];
    unsigned char *dst;
    Q9IOMAN_Addr block;
    Q9IOMAN_u32 size;
    Q9IOMAN_u32 granted;
    Q9IOMAN_u32 got;
    Q9IOMAN_u32 code;
    Q9IOMAN_u32 i;
    Q9IOMAN_Status status;

    *module = 0;
    status = pio_read(table, path, (Q9IOMAN_Addr)head, PIO_MOD_HEAD, caller, &got, error);
    if (status != Q9IOMAN_OK) {
        if (*error == Q9_ERR_EOF) {
            *error = 0;
            return Q9IOMAN_OK;
        }
        return status;
    }
    if (got == 0)
        return Q9IOMAN_OK;
    size = pio_get32((Q9IOMAN_Addr)head + PIO_MOD_SIZE);
    if (got != PIO_MOD_HEAD || pio_get16((Q9IOMAN_Addr)head) != PIO_MOD_SYNC ||
        size < PIO_MOD_MIN) {
        *error = Q9_ERR_BMID;
        return Q9IOMAN_E_BAD_MODULE;
    }
    block = 0;
    granted = 0;
    code = q9ioman_68k_alloc(size, &block, &granted);
    if (code != 0 || block == 0) {
        *error = code != 0 ? (Q9IOMAN_u16)code : Q9_ERR_MEMFUL;
        return Q9IOMAN_E_NO_PATH_SLOTS;
    }
    dst = (unsigned char *)block;
    for (i = 0; i < PIO_MOD_HEAD; ++i)
        dst[i] = head[i];
    status = pio_read(table, path, block + PIO_MOD_HEAD, size - PIO_MOD_HEAD, caller, &got,
                      error);
    if (status == Q9IOMAN_OK && got != size - PIO_MOD_HEAD) {
        *error = Q9_ERR_BMID;
        status = Q9IOMAN_E_BAD_MODULE;
    }
    if (status == Q9IOMAN_OK) {
        code = q9ioman_68k_vmodul(block, size);
        if (code != 0) {
            *error = (Q9IOMAN_u16)code;
            status = Q9IOMAN_E_BAD_MODULE;
        }
    }
    if (status != Q9IOMAN_OK) {
        q9ioman_68k_free(granted, block);
        return status;
    }
    *module = block;
    return Q9IOMAN_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_load
// Description:  Q$Load: opens a file (a relative name in the execution directory, whatever the
//               caller's mode), enters every module in it into the module directory and links the
//               first one. Output as for Q$Link: D0 type/language, D1 attributes/revision,
//               A1 execution entry, A2 module; A0 behind the name.
// Parameter:    Q9IOMAN_DevPathTable *table      path table
//               Q9IOMAN_Addr frame               caller's register frame (D0 mode, A0 name)
//               const Q9IOMAN_Caller *caller     calling process
//               Q9IOMAN_u16 *error               receives the Q9 error number
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK or the failure status
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_68k_load(Q9IOMAN_DevPathTable *table, Q9IOMAN_Addr frame,
                                const Q9IOMAN_Caller *caller, Q9IOMAN_u16 *error)
{
    Q9IOMAN_Status status;
    Q9IOMAN_Addr first;
    Q9IOMAN_Addr module;
    Q9IOMAN_u16 path;
    Q9IOMAN_u16 mode;
    Q9IOMAN_u16 ignored;
    Q9IOMAN_LinkInfo info;
    Q9IOMAN_u32 code;

    // A module is always looked for in the execution directory: the caller's mode only says
    // how to load it (the shell passes $80 without the execution bit).
    mode = PIO_MODE_READ | PIO_MODE_EXEC;
    if ((mode & (PIO_MODE_READ | PIO_MODE_EXEC)) == 0)
        mode = (Q9IOMAN_u16)(mode | PIO_MODE_READ);
    mode = (Q9IOMAN_u16)(mode & ~PIO_MODE_WRITE);
    status = q9ioman_68k_name_open(table,
                                   (const char *)(Q9IOMAN_Addr)pio_get32(frame + Q9IOMAN_R_A0),
                                   mode, 0, frame, caller, &path, error);
    if (status != Q9IOMAN_OK)
        return status;
    first = 0;
    for (;;) {
        status = pio_load_module(table, path, caller, &module, error);
        if (status != Q9IOMAN_OK || module == 0)
            break;
        if (first == 0)
            first = module;
    }
    q9ioman_68k_devpath_close(table, path, frame, caller, &ignored);
    if (first == 0) {
        if (status == Q9IOMAN_OK) {
            *error = Q9_ERR_BMID;
            status = Q9IOMAN_E_BAD_MODULE;
        }
        return status;
    }
    code = q9ioman_68k_link_info((const char *)(first + pio_get32(first + PIO_MOD_NAME)),
                                 &info);
    if (code != 0) {
        *error = (Q9IOMAN_u16)code;
        return Q9IOMAN_E_NOT_FOUND;
    }
    pio_set32(frame + Q9IOMAN_R_D0, info.tylang);
    pio_set32(frame + Q9IOMAN_R_D1, info.attrev);
    pio_set32(frame + Q9IOMAN_R_A1, (Q9IOMAN_u32)info.entry);
    pio_set32(frame + Q9IOMAN_R_A2, (Q9IOMAN_u32)info.module);
    *error = 0;
    return Q9IOMAN_OK;
}
