//-------------------------------------------------------------------------------------------------
// File:         test_q9ioman_68k_device.c
//
// Description:  Host tests of the 68k device layer: module decoding, binding, device table
//               with attach/detach and file manager paths. The kernel adapters are replaced by
//               a small simulated module directory, memory pool and call recorder; the modules
//               are synthetic images built by the test.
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
// 26-11-27| 0.11| Q$SGetSt: codes, owner check, no file manager call                       | cla
//---------+-----+--------------------------------------------------------------------------+------

#include <stdio.h>
#include <string.h>

#include "q9ioman_68k_pathdesc.h"

static int failed;
static int passed;

//-------------------------------------------------------------------------------------------------
// Function:     expect
// Description:  Records one check and prints failures.
// Parameter:    const char *what                 description of the check
//               int ok                           result
// Return:       void
//-------------------------------------------------------------------------------------------------
static void expect(const char *what, int ok)
{
    if (ok) {
        ++passed;
    } else {
        ++failed;
        printf("FAIL: %s\n", what);
    }
}

// ---- synthetic modules ------------------------------------------------------------------------

#define DESC_PORT   0x00ff8000UL
#define DRV_STATIC  0x120UL
#define DRV_TABLE   0x50UL
#define DRV_INIT    0x100UL
#define DRV_TERM    0x130UL
#define FM_TABLE    0x40UL

static unsigned char mod_desc[0x80];
static unsigned char mod_desc2[0x80];
static unsigned char mod_drv[0x200];
static unsigned char mod_fm[0x200];

static void put16(unsigned char *m, unsigned long at, unsigned long v)
{
    m[at] = (unsigned char)(v >> 8);
    m[at + 1] = (unsigned char)v;
}

static void put32(unsigned char *m, unsigned long at, unsigned long v)
{
    put16(m, at, v >> 16);
    put16(m, at + 2, v & 0xffffUL);
}

static unsigned long get16(const unsigned char *m, unsigned long at)
{
    return ((unsigned long)m[at] << 8) | m[at + 1];
}

static unsigned long get32(const unsigned char *m, unsigned long at)
{
    return (get16(m, at) << 16) | get16(m, at + 2);
}

static void make_header(unsigned char *m, unsigned long size, unsigned char type)
{
    memset(m, 0, size);
    put16(m, 0, Q9IOMAN_MOD_SYNC);
    put32(m, 4, size);
    m[0x12] = type;
}

static void make_descriptor(unsigned char *m, unsigned char mode)
{
    unsigned long i;

    make_header(m, sizeof(mod_desc), Q9IOMAN_MT_DESCRIPTOR);
    put32(m, 0x30, DESC_PORT);
    m[0x34] = 0x40;
    m[0x35] = 2;
    m[0x36] = 7;
    m[0x37] = mode;
    put16(m, 0x38, 0x60);
    put16(m, 0x3a, 0x68);
    put16(m, 0x46, 0x10);
    for (i = 0; i < 0x10; ++i)
        m[0x48 + i] = (unsigned char)(0x10 + i);
    memcpy(&m[0x60], "tfm", 4);
    memcpy(&m[0x68], "tdrv", 5);
}

static void make_modules(void)
{
    unsigned long i;

    make_descriptor(mod_desc, 0x03);
    make_descriptor(mod_desc2, 0x01);           // read-only device "ro0"

    make_header(mod_drv, sizeof(mod_drv), Q9IOMAN_MT_DRIVER);
    put32(mod_drv, 0x30, DRV_TABLE);
    put32(mod_drv, 0x38, DRV_STATIC);
    put16(mod_drv, DRV_TABLE + 0, DRV_INIT);
    put16(mod_drv, DRV_TABLE + 2, 0x110);
    put16(mod_drv, DRV_TABLE + 4, 0x118);
    put16(mod_drv, DRV_TABLE + 6, 0x120);
    put16(mod_drv, DRV_TABLE + 8, 0x128);
    put16(mod_drv, DRV_TABLE + 10, DRV_TERM);
    put16(mod_drv, DRV_TABLE + 12, 0);

    make_header(mod_fm, sizeof(mod_fm), Q9IOMAN_MT_FILEMANAGER);
    put32(mod_fm, 0x30, FM_TABLE);
    for (i = 0; i < Q9IOMAN_MANAGER_ENTRIES; ++i)
        put16(mod_fm, FM_TABLE + 2 * i, 0x20 + 8 * i);
}

// ---- simulated kernel -------------------------------------------------------------------------

typedef struct {
    const char *name;
    unsigned char *image;
    int links;
} SimModule;

static SimModule sim_dir[4];
static unsigned char sim_pool[8][0x400];
static int sim_pool_used[8];
static unsigned long sim_alloc_error;
static unsigned long sim_init_error;
static unsigned long sim_term_error;
static unsigned long sim_fm_error;
static int sim_inits;
static int sim_terms;
static int sim_fm_calls;
static Q9IOMAN_Addr sim_fm_entry;
static unsigned sim_cproc_at_call;         // PD_CPR while the file manager runs
static unsigned long sim_count_at_call;
static unsigned long sim_port_at_init;

static void sim_reset(void)
{
    memset(sim_dir, 0, sizeof(sim_dir));
    sim_dir[0].name = "tty0";
    sim_dir[0].image = mod_desc;
    sim_dir[1].name = "ro0";
    sim_dir[1].image = mod_desc2;
    sim_dir[2].name = "tfm";
    sim_dir[2].image = mod_fm;
    sim_dir[3].name = "tdrv";
    sim_dir[3].image = mod_drv;
    memset(sim_pool_used, 0, sizeof(sim_pool_used));
    sim_alloc_error = 0;
    sim_init_error = 0;
    sim_term_error = 0;
    sim_fm_error = 0;
    sim_inits = 0;
    sim_terms = 0;
    sim_fm_calls = 0;
    make_modules();
}

static int sim_links(void)
{
    return sim_dir[0].links + sim_dir[1].links + sim_dir[2].links + sim_dir[3].links;
}

static int sim_blocks(void)
{
    int i;
    int n = 0;

    for (i = 0; i < 8; ++i)
        n += sim_pool_used[i];
    return n;
}

// Module names end at '/' or NUL, like the kernel's name parser.
static int sim_name_match(const char *want, const char *name)
{
    size_t n = strlen(want);

    return strncmp(want, name, n) == 0 && (name[n] == 0 || name[n] == '/');
}

Q9IOMAN_u32 q9ioman_68k_link(const char *name, Q9IOMAN_u32 tylang, Q9IOMAN_Addr *module)
{
    int i;

    for (i = 0; i < 4; ++i) {
        if (sim_dir[i].name != 0 && sim_name_match(sim_dir[i].name, name) &&
            sim_dir[i].image[0x12] == (unsigned char)(tylang >> 8)) {
            ++sim_dir[i].links;
            *module = (Q9IOMAN_Addr)sim_dir[i].image;
            return 0;
        }
    }
    return Q9_ERR_MNF;
}

Q9IOMAN_u32 q9ioman_68k_unlink(Q9IOMAN_Addr module)
{
    int i;

    for (i = 0; i < 4; ++i) {
        if ((Q9IOMAN_Addr)sim_dir[i].image == module) {
            --sim_dir[i].links;
            return 0;
        }
    }
    return Q9_ERR_MNF;
}

// Path busy wait (q9ioman_68k_svc.c on the target): the host runs one process, so an owner
// other than the caller counts as gone.
Q9IOMAN_u16 q9ioman_68k_wait_owner(Q9IOMAN_u16 owner, Q9IOMAN_u16 self, int *gone)
{
    (void)owner;
    (void)self;
    *gone = 1;
    return 0;
}

Q9IOMAN_u32 q9ioman_68k_alloc(Q9IOMAN_u32 size, Q9IOMAN_Addr *address, Q9IOMAN_u32 *granted)
{
    int i;

    if (sim_alloc_error != 0)
        return sim_alloc_error;
    for (i = 0; i < 8; ++i) {
        if (!sim_pool_used[i] && size <= sizeof(sim_pool[i])) {
            sim_pool_used[i] = 1;
            memset(sim_pool[i], 0xee, sizeof(sim_pool[i]));     // stale data
            *address = (Q9IOMAN_Addr)sim_pool[i];
            *granted = (size + 15U) & ~15U;
            return 0;
        }
    }
    return Q9_ERR_MEMFUL;
}

Q9IOMAN_u32 q9ioman_68k_free(Q9IOMAN_u32 size, Q9IOMAN_Addr address)
{
    int i;

    (void)size;
    for (i = 0; i < 8; ++i) {
        if ((Q9IOMAN_Addr)sim_pool[i] == address && sim_pool_used[i]) {
            sim_pool_used[i] = 0;
            return 0;
        }
    }
    return Q9_ERR_PARAM;
}

Q9IOMAN_u32 q9ioman_68k_driver_call(Q9IOMAN_Addr entry, Q9IOMAN_Addr descriptor,
                                    Q9IOMAN_Addr statics, Q9IOMAN_Addr frame)
{
    (void)descriptor;
    (void)frame;
    if (entry == (Q9IOMAN_Addr)mod_drv + DRV_INIT) {
        ++sim_inits;
        sim_port_at_init = get32((const unsigned char *)statics, 0);
        return sim_init_error;
    }
    if (entry == (Q9IOMAN_Addr)mod_drv + DRV_TERM) {
        ++sim_terms;
        return sim_term_error;
    }
    return Q9_ERR_UNKSVC;
}

Q9IOMAN_u32 q9ioman_68k_fm_call(Q9IOMAN_Addr entry, Q9IOMAN_Addr path_desc, Q9IOMAN_Addr frame,
                                Q9IOMAN_u32 callcode)
{
    (void)callcode;
    (void)frame;
    ++sim_fm_calls;
    sim_fm_entry = entry;
    sim_count_at_call = get16((const unsigned char *)path_desc, Q9IOMAN_PD_COUNT);
    sim_cproc_at_call = get16((const unsigned char *)path_desc, Q9IOMAN_PD_CPROC);
    return sim_fm_error;
}

// ---- tests ------------------------------------------------------------------------------------

static void test_module_decoding(void)
{
    Q9IOMAN_DeviceDesc d;
    Q9IOMAN_DriverEntries de;
    Q9IOMAN_ManagerEntries me;

    sim_reset();
    expect("descriptor decodes",
           q9ioman_68k_parse_descriptor(mod_desc, sizeof(mod_desc), &d) == Q9IOMAN_OK);
    expect("descriptor port", d.port == DESC_PORT);
    expect("descriptor irq fields", d.vector == 0x40 && d.irq_level == 2 && d.priority == 7);
    expect("descriptor mode", d.mode == 0x03);
    expect("descriptor options", d.option_size == 0x10 && d.options_offset == 0x48 &&
                                 d.device_type == 0x10);
    expect("descriptor names", d.manager_name_offset == 0x60 && d.driver_name_offset == 0x68);

    mod_desc[0] = 0;
    expect("bad sync rejected",
           q9ioman_68k_parse_descriptor(mod_desc, sizeof(mod_desc), &d) == Q9IOMAN_E_BAD_MODULE);
    sim_reset();
    put16(mod_desc, 0x38, 0x90);
    expect("name outside module rejected",
           q9ioman_68k_parse_descriptor(mod_desc, sizeof(mod_desc), &d) == Q9IOMAN_E_BAD_MODULE);
    sim_reset();
    put16(mod_desc, 0x46, 0x40);
    expect("option table outside module rejected",
           q9ioman_68k_parse_descriptor(mod_desc, sizeof(mod_desc), &d) == Q9IOMAN_E_BAD_MODULE);
    sim_reset();
    expect("wrong type rejected",
           q9ioman_68k_parse_descriptor(mod_drv, sizeof(mod_drv), &d) == Q9IOMAN_E_BAD_MODULE);
    expect("size larger than readable range rejected",
           q9ioman_68k_parse_descriptor(mod_desc, 0x70, &d) == Q9IOMAN_E_BAD_MODULE);

    expect("driver decodes",
           q9ioman_68k_driver_entries(mod_drv, sizeof(mod_drv), &de) == Q9IOMAN_OK);
    expect("driver table taken from header",
           de.entry[Q9IOMAN_DRV_INIT] == DRV_INIT && de.entry[Q9IOMAN_DRV_TERM] == DRV_TERM &&
           de.entry[6] == 0);
    expect("driver static size", de.static_size == DRV_STATIC);
    put16(mod_drv, DRV_TABLE, 0x101);
    expect("odd driver entry rejected",
           q9ioman_68k_driver_entries(mod_drv, sizeof(mod_drv), &de) == Q9IOMAN_E_BAD_MODULE);
    put16(mod_drv, DRV_TABLE, 0);
    expect("driver without init rejected",
           q9ioman_68k_driver_entries(mod_drv, sizeof(mod_drv), &de) == Q9IOMAN_E_BAD_MODULE);
    sim_reset();
    put32(mod_drv, 0x30, 0x1fa);
    expect("driver table outside module rejected",
           q9ioman_68k_driver_entries(mod_drv, sizeof(mod_drv), &de) == Q9IOMAN_E_BAD_MODULE);

    sim_reset();
    expect("file manager decodes",
           q9ioman_68k_manager_entries(mod_fm, sizeof(mod_fm), &me) == Q9IOMAN_OK);
    expect("file manager entries relative to table",
           me.entry[0] == FM_TABLE + 0x20 && me.entry[12] == FM_TABLE + 0x20 + 8 * 12);
    put16(mod_fm, FM_TABLE + 2, 0x8000);
    expect("backward file manager entry rejected",
           q9ioman_68k_manager_entries(mod_fm, sizeof(mod_fm), &me) == Q9IOMAN_E_BAD_MODULE);
    sim_reset();
    put16(mod_fm, FM_TABLE + 4, 0);
    expect("missing file manager entry is 0",
           q9ioman_68k_manager_entries(mod_fm, sizeof(mod_fm), &me) == Q9IOMAN_OK &&
           me.entry[2] == 0);
}

static void test_bind(void)
{
    Q9IOMAN_DeviceBinding b;
    Q9IOMAN_DeviceDesc d;
    Q9IOMAN_ManagerEntries me;
    Q9IOMAN_DriverEntries de;
    Q9IOMAN_u16 error;

    sim_reset();
    expect("bind succeeds", q9ioman_68k_bind("tty0/x", &b, &d, &me, &de, &error) == Q9IOMAN_OK);
    expect("bind error 0", error == 0);
    expect("bind links three modules", sim_links() == 3);
    expect("bind addresses", b.descriptor == (Q9IOMAN_Addr)mod_desc &&
                             b.manager == (Q9IOMAN_Addr)mod_fm &&
                             b.driver == (Q9IOMAN_Addr)mod_drv);
    q9ioman_68k_unbind(&b);
    expect("unbind gives links back", sim_links() == 0 && b.descriptor == 0);

    expect("unknown device not found",
           q9ioman_68k_bind("nodev", &b, &d, &me, &de, &error) == Q9IOMAN_E_NOT_FOUND &&
           error == Q9_ERR_MNF);
    sim_dir[3].name = 0;
    expect("missing driver not found",
           q9ioman_68k_bind("tty0", &b, &d, &me, &de, &error) == Q9IOMAN_E_NOT_FOUND);
    expect("failed bind leaves no links", sim_links() == 0);
    sim_reset();
    put32(mod_fm, 0x30, 0x1f8);
    expect("bad file manager rejected",
           q9ioman_68k_bind("tty0", &b, &d, &me, &de, &error) == Q9IOMAN_E_BAD_MODULE &&
           error == Q9_ERR_BMID);
    expect("bad module leaves no links", sim_links() == 0);
}

static void test_attach_detach(void)
{
    Q9IOMAN_DevEntry table[2];
    Q9IOMAN_DevEntry *e;
    Q9IOMAN_DevEntry *e2;
    Q9IOMAN_u16 error;
    const unsigned char *s;

    sim_reset();
    q9ioman_68k_devtab_init(table, 2);
    e = 0;
    expect("first attach succeeds",
           q9ioman_68k_attach(table, 2, "tty0", 3, 0, &e, &error) == Q9IOMAN_OK && e == &table[0]);
    expect("first attach runs init once", sim_inits == 1);
    expect("port stored before init", sim_port_at_init == DESC_PORT);
    s = (const unsigned char *)e->statics;
    expect("static storage cleared", s[4] == 0 && s[DRV_STATIC - 1] == 0);
    expect("entry fields", e->users == 1 && e->state == Q9IOMAN_DEV_READY &&
                           e->static_size >= DRV_STATIC);
    expect("attach keeps three links", sim_links() == 3);

    e2 = 0;
    expect("second attach succeeds",
           q9ioman_68k_attach(table, 2, "tty0/dir", 1, 0, &e2, &error) == Q9IOMAN_OK);
    expect("second attach shares the entry", e2 == e && e->users == 2 && sim_inits == 1);
    expect("second attach keeps three links", sim_links() == 3);

    expect("mode not allowed by device",
           q9ioman_68k_attach(table, 2, "ro0", 2, 0, &e2, &error) == Q9IOMAN_E_WRONG_MODE &&
           error == Q9_ERR_BMODE);
    expect("mode failure leaves links", sim_links() == 3);

    expect("detach counts down",
           q9ioman_68k_detach(table, 2, e, 0, &error) == Q9IOMAN_OK && e->users == 1 &&
           sim_terms == 0);
    sim_term_error = 0xf6;
    expect("failing term keeps device",
           q9ioman_68k_detach(table, 2, e, 0, &error) == Q9IOMAN_E_BUSY && error == 0xf6 &&
           e->state == Q9IOMAN_DEV_READY && e->users == 1);
    sim_term_error = 0;
    expect("last detach releases",
           q9ioman_68k_detach(table, 2, e, 0, &error) == Q9IOMAN_OK && sim_terms == 2);
    expect("release frees all", sim_links() == 0 && sim_blocks() == 0 &&
                                table[0].state == Q9IOMAN_DEV_FREE);
    expect("detach of free entry rejected",
           q9ioman_68k_detach(table, 2, e, 0, &error) == Q9IOMAN_E_INVALID_ARGUMENT);

    sim_alloc_error = Q9_ERR_MEMFUL;
    expect("no memory",
           q9ioman_68k_attach(table, 2, "tty0", 1, 0, &e, &error) != Q9IOMAN_OK &&
           error == Q9_ERR_MEMFUL);
    expect("no memory leaves nothing", sim_links() == 0 && table[0].state == Q9IOMAN_DEV_FREE);
    sim_alloc_error = 0;

    sim_init_error = 0xf4;
    expect("failing init",
           q9ioman_68k_attach(table, 2, "tty0", 1, 0, &e, &error) != Q9IOMAN_OK &&
           error == 0xf4);
    expect("failing init leaves nothing", sim_links() == 0 && sim_blocks() == 0 &&
                                         table[0].state == Q9IOMAN_DEV_FREE);
    sim_init_error = 0;

    expect("attach into a one-entry table",
           q9ioman_68k_attach(table, 1, "tty0", 1, 0, &e, &error) == Q9IOMAN_OK);
    expect("full device table",
           q9ioman_68k_attach(table, 1, "ro0", 1, 0, &e2, &error) == Q9IOMAN_E_REGISTRY_FULL &&
           error == Q9_ERR_DEVOVF);
    q9ioman_68k_detach(table, 1, e, 0, &error);
    expect("table empty again", sim_links() == 0 && sim_blocks() == 0);
}

static void test_paths(void)
{
    Q9IOMAN_DevEntry devices[2];
    Q9IOMAN_DevPath slots[3];
    Q9IOMAN_DevPathTable t;
    Q9IOMAN_Caller caller;
    Q9IOMAN_u16 p1;
    Q9IOMAN_u16 p2;
    Q9IOMAN_u16 error;
    const unsigned char *pd1;
    const unsigned char *pd2;
    const unsigned char *statics;
    Q9IOMAN_Addr fm = (Q9IOMAN_Addr)mod_fm;
    unsigned char sframe[0x48];

    sim_reset();
    q9ioman_68k_devtab_init(devices, 2);
    t.slots = slots;
    t.slot_count = 3;
    t.devices = devices;
    t.device_count = 2;
    q9ioman_68k_devpath_init(&t);
    caller.id = 7;
    caller.user = 0x00010002UL;

    expect("path number range", q9ioman_68k_is_devpath(33) && q9ioman_68k_is_devpath(62) &&
                                !q9ioman_68k_is_devpath(32) && !q9ioman_68k_is_devpath(63));

    expect("open succeeds",
           q9ioman_68k_devpath_open(&t, "tty0/file", 1, 0, 0x1000, &caller, &p1, &error) ==
               Q9IOMAN_OK && p1 == 33);
    expect("open calls the open entry", sim_fm_entry == fm + FM_TABLE + 0x20 + 8);
    pd1 = (const unsigned char *)slots[0].pd;
    expect("descriptor number and mode", get16(pd1, Q9IOMAN_PD_NUMBER) == 33 &&
                                         pd1[Q9IOMAN_PD_MODE] == 1);
    expect("descriptor caller", sim_cproc_at_call == 7 &&
                                get16(pd1, Q9IOMAN_PD_CPROC) == 0 &&
                                get16(pd1, Q9IOMAN_PD_LPROC) == 7 &&
                                get32(pd1, Q9IOMAN_PD_FRAME) == 0x1000 &&
                                get32(pd1, Q9IOMAN_PD_USER) == 0x00010002UL);
    expect("descriptor count", get16(pd1, Q9IOMAN_PD_COUNT) == 1);
    expect("descriptor options", pd1[Q9IOMAN_PD_OPTIONS] == 0x10 &&
                                 pd1[Q9IOMAN_PD_OPTIONS + 15] == 0x1f &&
                                 pd1[Q9IOMAN_PD_OPTIONS + 16] == 0);
    statics = (const unsigned char *)devices[0].statics;
    expect("path list head", get32(statics, Q9IOMAN_DEV_PATHS_OFF) ==
                             (Q9IOMAN_u32)(Q9IOMAN_Addr)pd1);

    expect("create succeeds",
           q9ioman_68k_devpath_open(&t, "tty0/new", 3, 1, 0x1000, &caller, &p2, &error) ==
               Q9IOMAN_OK && p2 == 34);
    expect("create calls the create entry", sim_fm_entry == fm + FM_TABLE + 0x20);
    pd2 = (const unsigned char *)slots[1].pd;
    expect("new path heads the list",
           get32(statics, Q9IOMAN_DEV_PATHS_OFF) == (Q9IOMAN_u32)(Q9IOMAN_Addr)pd2 &&
           get32(pd2, Q9IOMAN_PD_NEXT) == (Q9IOMAN_u32)(Q9IOMAN_Addr)pd1);
    expect("device has two users", devices[0].users == 2);

    caller.id = 9;
    expect("read forwarded",
           q9ioman_68k_devpath_call(&t, p1, 0x89, 0x2000, &caller, &error) == Q9IOMAN_OK &&
           sim_fm_entry == fm + FM_TABLE + 0x20 + 8 * 6);
    expect("read refreshes caller", sim_cproc_at_call == 9 &&
                                    get16(pd1, Q9IOMAN_PD_CPROC) == 0 &&
                                    get16(pd1, Q9IOMAN_PD_LPROC) == 9 &&
                                    get32(pd1, Q9IOMAN_PD_FRAME) == 0x2000);
    sim_fm_error = 0xd3;
    expect("file manager error passed on",
           q9ioman_68k_devpath_call(&t, p2, 0x8a, 0x2000, &caller, &error) != Q9IOMAN_OK &&
           error == 0xd3);
    sim_fm_error = 0;

    // Access mode (reference manager): Read/ReadLn need mode 5, Write/WritLn mode 2.
    sim_fm_calls = 0;
    expect("write on read-only path: E$BMode, file manager not called",
           q9ioman_68k_devpath_call(&t, p1, 0x8a, 0x2000, &caller, &error) ==
               Q9IOMAN_E_WRONG_MODE && error == Q9_ERR_BMODE &&
           q9ioman_68k_devpath_call(&t, p1, 0x8c, 0x2000, &caller, &error) ==
               Q9IOMAN_E_WRONG_MODE && error == Q9_ERR_BMODE &&
           sim_fm_calls == 0);
    ((unsigned char *)slots[0].pd)[Q9IOMAN_PD_MODE] = 2;
    expect("read on write-only path: E$BMode",
           q9ioman_68k_devpath_call(&t, p1, 0x89, 0x2000, &caller, &error) ==
               Q9IOMAN_E_WRONG_MODE && error == Q9_ERR_BMODE &&
           q9ioman_68k_devpath_call(&t, p1, 0x8b, 0x2000, &caller, &error) ==
               Q9IOMAN_E_WRONG_MODE && error == Q9_ERR_BMODE &&
           sim_fm_calls == 0);
    expect("seek and getstt need no mode",
           q9ioman_68k_devpath_call(&t, p1, 0x88, 0x2000, &caller, &error) == Q9IOMAN_OK &&
           sim_fm_calls == 1);
    ((unsigned char *)slots[0].pd)[Q9IOMAN_PD_MODE] = 4;
    expect("execute mode allows read",
           q9ioman_68k_devpath_call(&t, p1, 0x89, 0x2000, &caller, &error) == Q9IOMAN_OK &&
           sim_fm_calls == 2);
    ((unsigned char *)slots[0].pd)[Q9IOMAN_PD_MODE] = 1;
    expect("non-path service rejected",
           q9ioman_68k_devpath_call(&t, p1, 0x84, 0x2000, &caller, &error) != Q9IOMAN_OK &&
           error == Q9_ERR_UNKSVC);
    expect("unknown path rejected",
           q9ioman_68k_devpath_call(&t, 35, 0x89, 0x2000, &caller, &error) ==
               Q9IOMAN_E_INVALID_PATH && error == Q9_ERR_BPNUM);

    // Q$SGetSt: frame with D1.w = status code and A0 = 0 (no buffer; only the checks matter).
    memset(sframe, 0, sizeof(sframe));
    sframe[Q9IOMAN_FRAME_D1 + 3] = (unsigned char)Q9IOMAN_SS_DEVNM;
    sim_fm_entry = 0;
    caller.user = 0x00030004UL;
    expect("sgetst devnm for anyone",
           q9ioman_68k_devpath_sgetst(&t, p1, (Q9IOMAN_Addr)sframe, &caller, &error) ==
               Q9IOMAN_OK && error == 0);
    sframe[Q9IOMAN_FRAME_D1 + 3] = (unsigned char)Q9IOMAN_SS_OPT;
    expect("sgetst opt refused to another user",
           q9ioman_68k_devpath_sgetst(&t, p1, (Q9IOMAN_Addr)sframe, &caller, &error) !=
               Q9IOMAN_OK && error == Q9_ERR_PERMIT);
    caller.user = 0x00010002UL;
    expect("sgetst opt for the owner",
           q9ioman_68k_devpath_sgetst(&t, p1, (Q9IOMAN_Addr)sframe, &caller, &error) ==
               Q9IOMAN_OK && error == 0);
    caller.user = 0;
    expect("sgetst opt for the super user",
           q9ioman_68k_devpath_sgetst(&t, p1, (Q9IOMAN_Addr)sframe, &caller, &error) ==
               Q9IOMAN_OK && error == 0);
    sframe[Q9IOMAN_FRAME_D1 + 3] = 2;               // SS_Size: file manager business
    expect("sgetst other code unknown",
           q9ioman_68k_devpath_sgetst(&t, p1, (Q9IOMAN_Addr)sframe, &caller, &error) !=
               Q9IOMAN_OK && error == Q9_ERR_UNKSVC);
    expect("sgetst unknown path",
           q9ioman_68k_devpath_sgetst(&t, 35, (Q9IOMAN_Addr)sframe, &caller, &error) ==
               Q9IOMAN_E_INVALID_PATH && error == Q9_ERR_BPNUM);
    expect("sgetst never calls the file manager", sim_fm_entry == 0);
    caller.user = 0x00010002UL;

    expect("close tail path",
           q9ioman_68k_devpath_close(&t, p1, 0x3000, &caller, &error) == Q9IOMAN_OK);
    expect("close entry sees count 0", sim_fm_entry == fm + FM_TABLE + 0x20 + 8 * 12 &&
                                       sim_count_at_call == 0);
    expect("tail unchained", get32(statics, Q9IOMAN_DEV_PATHS_OFF) ==
                                 (Q9IOMAN_u32)(Q9IOMAN_Addr)pd2 &&
                             get32(pd2, Q9IOMAN_PD_NEXT) == 0);
    expect("close detaches once", devices[0].users == 1 && slots[0].state == Q9IOMAN_DEV_FREE);
    expect("closed path is gone",
           q9ioman_68k_devpath_close(&t, p1, 0x3000, &caller, &error) ==
               Q9IOMAN_E_INVALID_PATH);

    sim_fm_error = 0xd6;
    expect("failing open",
           q9ioman_68k_devpath_open(&t, "tty0/none", 1, 0, 0x1000, &caller, &p1, &error) !=
               Q9IOMAN_OK && error == 0xd6);
    sim_fm_error = 0;
    expect("failing open undone", slots[0].state == Q9IOMAN_DEV_FREE && devices[0].users == 1 &&
                                  get32(statics, Q9IOMAN_DEV_PATHS_OFF) ==
                                      (Q9IOMAN_u32)(Q9IOMAN_Addr)pd2);

    expect("open on unknown device",
           q9ioman_68k_devpath_open(&t, "nodev", 1, 0, 0x1000, &caller, &p1, &error) ==
               Q9IOMAN_E_NOT_FOUND && error == Q9_ERR_MNF);

    q9ioman_68k_devpath_open(&t, "tty0/a", 1, 0, 0, &caller, &p1, &error);
    q9ioman_68k_devpath_open(&t, "tty0/b", 1, 0, 0, &caller, &p1, &error);
    expect("path table full",
           q9ioman_68k_devpath_open(&t, "tty0/c", 1, 0, 0, &caller, &p1, &error) ==
               Q9IOMAN_E_NO_PATH_SLOTS && error == Q9_ERR_PTHFUL);
    q9ioman_68k_devpath_close(&t, 33, 0, &caller, &error);
    q9ioman_68k_devpath_close(&t, 34, 0, &caller, &error);
    q9ioman_68k_devpath_close(&t, 35, 0, &caller, &error);
    expect("everything released", sim_links() == 0 && sim_blocks() == 0 &&
                                  devices[0].state == Q9IOMAN_DEV_FREE);
}

int main(void)
{
    test_module_decoding();
    test_bind();
    test_attach_detach();
    test_paths();
    printf("%d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
