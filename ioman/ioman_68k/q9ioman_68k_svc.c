//-------------------------------------------------------------------------------------------------
// File:         q9ioman_68k_svc.c
//
// Description:  System services of the 68k I/O manager that are not path services:
//               Q$IOQu   the caller waits until the process that holds a device has left its
//                        file manager call; the queue is a table of this manager (waiter, owner),
//                        woken at the end of every service of the owner. A waiter whose owner
//                        no longer exists returns at once (as the reference manager does).
//               Q$IODel  tells whether a module is still used by the device table.
//               Q$PErr   prints "ERROR #ggg:nnn" on the error path of the caller, followed by
//                        the text of a message file if the caller passes a path to one.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-26| 0.10| Initial version                                                          | cla
// 26-11-26| 0.11| Q$IOQu: no wait for an owner that has ended; path busy wait               | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9ioman_68k.h"
#include "q9ioman_68k_pathdesc.h"
#include "q9ioman_68k_svc.h"

#define SVC_SG_CURPROC     0x4cUL   // system globals: current process descriptor
#define SVC_PD_SIGNAL      0x26UL   // process descriptor: pending signal
#define SVC_PD_PATHS       0x168UL  // process descriptor: path table (words)
#define SVC_PATH_NUMBER    0x7fffU  // path table word without the ownership mark
#define SVC_PROC_PATHS     32       // words in the path table
#define SVC_ERR_PATH       2        // standard error path
#define SVC_SIG_WAKE       1        // wake-up signal
#define SVC_SIG_DEADLY_END 32       // signals below this number (except wake-up) end a wait
#define SVC_QUEUE          32       // entries of the I/O queue
#define SVC_POLL_TICKS     8        // Q$IOQu: longest sleep before the owner is checked again
#define SVC_FRAME_SIZE     72       // register frame (Q9IOMAN_R_SIZE; QCC needs a decimal size)
#define SVC_LINE_MAX       82       // message line: 80 characters, CR, zero
#define SVC_KEY_LEN        7        // "ggg:nnn" at the start of a message line
#define SVC_DIGITS         3        // digits per part of the error number
#define SVC_TEN            10       // decimal digit weights
#define SVC_HUNDRED        100
#define SVC_CHAR_CR        13       // line end
#define SVC_CHAR_SPACE     ' '      // continuation lines start with a blank

// One waiting process: it sleeps until the owner has left its service.
typedef struct {
    Q9IOMAN_u16 waiter;             // process id, 0 = entry free
    Q9IOMAN_u16 owner;              // process id the waiter queued behind
} SvcQueueEntry;

static SvcQueueEntry svc_queue[SVC_QUEUE];

//-------------------------------------------------------------------------------------------------
// Function:     svc_get32 / svc_get16 / svc_set32
// Description:  Big-endian access to kernel structures and frames.
// Parameter:    Q9IOMAN_Addr at                  address
//               Q9IOMAN_u32 value                value to store (set function)
// Return:       value read / void
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_u32 svc_get32(Q9IOMAN_Addr at)
{
    const unsigned char *b = (const unsigned char *)at;

    return ((Q9IOMAN_u32)b[0] << 24) | ((Q9IOMAN_u32)b[1] << 16) |
           ((Q9IOMAN_u32)b[2] << 8) | (Q9IOMAN_u32)b[3];
}

static Q9IOMAN_u16 svc_get16(Q9IOMAN_Addr at)
{
    const unsigned char *b = (const unsigned char *)at;

    return (Q9IOMAN_u16)(((Q9IOMAN_u16)b[0] << 8) | b[1]);
}

static void svc_set32(Q9IOMAN_Addr at, Q9IOMAN_u32 value)
{
    unsigned char *b = (unsigned char *)at;

    b[0] = (unsigned char)(value >> 24);
    b[1] = (unsigned char)(value >> 16);
    b[2] = (unsigned char)(value >> 8);
    b[3] = (unsigned char)value;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_ioqu
// Description:  Q$IOQu: queues the caller behind the owner and sleeps until the owner wakes it
//               (q9ioman_68k_ioq_wake), a deadly signal arrives or the owner has ended. An owner
//               that ends after its last service never wakes anyone, so the sleep is limited to
//               SVC_POLL_TICKS and the owner is looked up again after each one; an owner that
//               does not exist at the call is not waited for at all.
// Parameter:    Q9IOMAN_u16 owner                process id the caller waits for (D0.w)
//               Q9IOMAN_u16 self                 process id of the caller
//               Q9IOMAN_u16 *error               receives the Q9 error number
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK or the failure status
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_68k_ioqu(Q9IOMAN_u16 owner, Q9IOMAN_u16 self, Q9IOMAN_u16 *error)
{
    SvcQueueEntry *e;
    Q9IOMAN_Addr proc;
    Q9IOMAN_u16 sig;
    Q9IOMAN_u16 i;

    *error = 0;
    if (owner == 0 || owner == self || q9ioman_68k_gprocp(owner) != 0)
        return Q9IOMAN_OK;
    e = 0;
    for (i = 0; i < SVC_QUEUE; ++i) {
        if (svc_queue[i].waiter == 0) {
            e = &svc_queue[i];
            break;
        }
    }
    if (e == 0) {
        // Queue full: let the caller try again after one sleep.
        q9ioman_68k_sleep(1);
        return Q9IOMAN_OK;
    }
    e->waiter = self;
    e->owner = owner;
    proc = (Q9IOMAN_Addr)svc_get32(SVC_SG_CURPROC);
    while (e->waiter == self) {
        q9ioman_68k_sleep(SVC_POLL_TICKS);
        if (e->waiter != self)
            break;
        if (q9ioman_68k_gprocp(owner) != 0)
            break;
        sig = proc != 0 ? svc_get16(proc + SVC_PD_SIGNAL) : 0;
        if (sig != 0 && sig != SVC_SIG_WAKE && sig < SVC_SIG_DEADLY_END)
            break;
    }
    if (e->waiter == self)
        e->waiter = 0;
    return Q9IOMAN_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_wait_owner
// Description:  One wait of the path busy loop (pd_fm_call): queues the caller behind the
//               process inside a call on the path. The owner wakes it when it leaves its service.
// Parameter:    Q9IOMAN_u16 owner                process in the call (PD_CPR)
//               Q9IOMAN_u16 self                 calling process
//               int *gone                        set to 1 if the owner no longer exists
// Return:       Q9IOMAN_u16                      0 = look at the path again, else the deadly
//                                                signal as error number
//-------------------------------------------------------------------------------------------------
Q9IOMAN_u16 q9ioman_68k_wait_owner(Q9IOMAN_u16 owner, Q9IOMAN_u16 self, int *gone)
{
    Q9IOMAN_Addr proc;
    Q9IOMAN_u16 sig;
    Q9IOMAN_u16 ignored;

    *gone = 0;
    if (q9ioman_68k_gprocp(owner) != 0) {
        *gone = 1;
        return 0;
    }
    q9ioman_68k_ioqu(owner, self, &ignored);
    proc = (Q9IOMAN_Addr)svc_get32(SVC_SG_CURPROC);
    sig = proc != 0 ? svc_get16(proc + SVC_PD_SIGNAL) : 0;
    if (sig != 0 && sig != SVC_SIG_WAKE && sig < SVC_SIG_DEADLY_END)
        return sig;
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_ioq_wake
// Description:  Wakes every process queued behind the given one. Called when that process
//               leaves a service of this manager (its file manager call is over).
// Parameter:    Q9IOMAN_u16 owner                process id
// Return:       void
//-------------------------------------------------------------------------------------------------
void q9ioman_68k_ioq_wake(Q9IOMAN_u16 owner)
{
    Q9IOMAN_u16 i;
    Q9IOMAN_u16 waiter;

    if (owner == 0)
        return;
    for (i = 0; i < SVC_QUEUE; ++i) {
        if (svc_queue[i].waiter != 0 && svc_queue[i].owner == owner) {
            waiter = svc_queue[i].waiter;
            svc_queue[i].waiter = 0;
            q9ioman_68k_send(waiter, SVC_SIG_WAKE);
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_iodel
// Description:  Q$IODel: a module about to be removed must not be a driver, file manager or
//               descriptor of an entry of the device table.
// Parameter:    Q9IOMAN_DevPathTable *table      path table with the device table
//               Q9IOMAN_Addr module              module (A0)
//               Q9IOMAN_u16 *error               receives Q9_ERR_MODBSY if it is in use
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK or Q9IOMAN_E_BUSY
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_68k_iodel(Q9IOMAN_DevPathTable *table, Q9IOMAN_Addr module,
                                 Q9IOMAN_u16 *error)
{
    Q9IOMAN_DevEntry *devs;
    Q9IOMAN_DevEntry *e;
    Q9IOMAN_u16 i;

    *error = 0;
    devs = table->devices;
    for (i = 0; i < table->device_count; ++i) {
        e = &devs[i];
        if (e->state == Q9IOMAN_DEV_FREE)
            continue;
        if (e->driver == module || e->manager == module || e->descriptor == module) {
            *error = Q9_ERR_MODBSY;
            return Q9IOMAN_E_BUSY;
        }
    }
    return Q9IOMAN_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_system_path
// Description:  System path number behind a process path number of the current process.
// Parameter:    Q9IOMAN_u16 local                process path number
// Return:       Q9IOMAN_u16                      system path number, 0 if none
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_u16 svc_system_path(Q9IOMAN_u16 local)
{
    Q9IOMAN_Addr proc;

    proc = (Q9IOMAN_Addr)svc_get32(SVC_SG_CURPROC);
    if (proc == 0 || local >= SVC_PROC_PATHS)
        return 0;
    return (Q9IOMAN_u16)(svc_get16(proc + SVC_PD_PATHS + local + local) & SVC_PATH_NUMBER);
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_path_io
// Description:  One path service on a file manager path with a private register frame.
// Parameter:    Q9IOMAN_DevPathTable *table      path table
//               Q9IOMAN_u16 path                 system path number
//               Q9IOMAN_u16 callcode             Q9_IO_READLN, Q9_IO_WRITLN or Q9_IO_SEEK
//               Q9IOMAN_Addr buffer              data (0 for seek)
//               Q9IOMAN_u32 count                bytes, or the position for seek
//               const Q9IOMAN_Caller *caller     calling process
//               Q9IOMAN_u32 *done                receives the bytes transferred
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK or the failure status
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_Status svc_path_io(Q9IOMAN_DevPathTable *table, Q9IOMAN_u16 path,
                                  Q9IOMAN_u16 callcode, Q9IOMAN_Addr buffer, Q9IOMAN_u32 count,
                                  const Q9IOMAN_Caller *caller, Q9IOMAN_u32 *done)
{
    unsigned char frame[SVC_FRAME_SIZE];
    Q9IOMAN_u16 i;
    Q9IOMAN_u16 error;
    Q9IOMAN_Status status;

    for (i = 0; i < SVC_FRAME_SIZE; ++i)
        frame[i] = 0;
    svc_set32((Q9IOMAN_Addr)frame + Q9IOMAN_R_D0, path);
    svc_set32((Q9IOMAN_Addr)frame + Q9IOMAN_R_D1, count);
    svc_set32((Q9IOMAN_Addr)frame + Q9IOMAN_R_A0, (Q9IOMAN_u32)buffer);
    status = q9ioman_68k_devpath_call(table, path, callcode, (Q9IOMAN_Addr)frame, caller,
                                      &error);
    *done = status == Q9IOMAN_OK ? svc_get32((Q9IOMAN_Addr)frame + Q9IOMAN_R_D1) : 0;
    return status;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_put_number
// Description:  Writes a number as three decimal digits.
// Parameter:    char *dst                        target (three bytes)
//               Q9IOMAN_u16 value                0 .. 999
// Return:       void
//-------------------------------------------------------------------------------------------------
static void svc_put_number(char *dst, Q9IOMAN_u16 value)
{
    int i;
    Q9IOMAN_u16 step;

    // Subtraction instead of division: the module has no division helper.
    for (i = 0; i < SVC_DIGITS; ++i) {
        step = i == 0 ? SVC_HUNDRED : (i == 1 ? SVC_TEN : 1);
        dst[i] = '0';
        while (value >= step) {
            value = (Q9IOMAN_u16)(value - step);
            dst[i] = (char)(dst[i] + 1);
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_perr
// Description:  Q$PErr: "ERROR #ggg:nnn" on the error path of the caller. With a message path
//               the file is searched from its start for a line that begins with "ggg:nnn"; that
//               line and the continuation lines after it (starting with a blank) are printed.
//               Nothing is reported back: the service never fails.
// Parameter:    Q9IOMAN_DevPathTable *table      path table
//               Q9IOMAN_u16 message_path         process path of the message file, 0 = none
//               Q9IOMAN_u16 code                 error number
//               const Q9IOMAN_Caller *caller     calling process
// Return:       void
//-------------------------------------------------------------------------------------------------
void q9ioman_68k_perr(Q9IOMAN_DevPathTable *table, Q9IOMAN_u16 message_path, Q9IOMAN_u16 code,
                      const Q9IOMAN_Caller *caller)
{
    char text[SVC_LINE_MAX];
    char key[SVC_KEY_LEN];
    const char *head;
    Q9IOMAN_u16 out;
    Q9IOMAN_u16 msg;
    Q9IOMAN_u32 n;
    Q9IOMAN_u32 i;
    int found;

    out = svc_system_path(SVC_ERR_PATH);
    if (!q9ioman_68k_is_devpath(out))
        return;
    svc_put_number(key, (Q9IOMAN_u16)(code >> 8));
    key[SVC_DIGITS] = ':';
    svc_put_number(key + SVC_DIGITS + 1, (Q9IOMAN_u16)(code & 0xffU));

    head = "ERROR #";
    n = 0;
    while (head[n] != 0) {
        text[n] = head[n];
        ++n;
    }
    for (i = 0; i < SVC_KEY_LEN; ++i)
        text[n++] = key[i];
    text[n++] = SVC_CHAR_CR;
    svc_path_io(table, out, Q9_IO_WRITLN, (Q9IOMAN_Addr)text, n, caller, &n);

    msg = message_path != 0 ? svc_system_path(message_path) : 0;
    if (!q9ioman_68k_is_devpath(msg))
        return;
    if (svc_path_io(table, msg, Q9_IO_SEEK, 0, 0, caller, &n) != Q9IOMAN_OK)
        return;
    found = 0;
    for (;;) {
        if (svc_path_io(table, msg, Q9_IO_READLN, (Q9IOMAN_Addr)text, SVC_LINE_MAX - 1, caller,
                        &n) != Q9IOMAN_OK || n == 0)
            break;
        if (found) {
            if (text[0] != SVC_CHAR_SPACE)
                break;
            svc_path_io(table, out, Q9_IO_WRITLN, (Q9IOMAN_Addr)text, n, caller, &n);
            continue;
        }
        if (n <= SVC_KEY_LEN)
            continue;
        i = 0;
        while (i < SVC_KEY_LEN && text[i] == key[i])
            ++i;
        if (i == SVC_KEY_LEN) {
            found = 1;
            svc_path_io(table, out, Q9_IO_WRITLN, (Q9IOMAN_Addr)text, n, caller, &n);
        }
    }
}
