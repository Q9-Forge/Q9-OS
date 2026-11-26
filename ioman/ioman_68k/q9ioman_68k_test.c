//-------------------------------------------------------------------------------------------------
// File:         q9ioman_68k_test.c
//
// Description:  Test build only (make module Q9_TEST_BACKEND=1): an in-memory backend for the
//               prefix "/q9t" and the bodies of the test services $75 .. $77, which let a test
//               program check binding, attach and detach directly. Never ship a module that
//               contains this file.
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

#include "q9ioman_68k.h"
#include "q9ioman_68k_target.h"

#ifdef Q9IOMAN_TEST_BACKEND

// The entry table is filled at run time: a statically initialized table of function pointers
// would need absolute relocations in the position-independent module. It is declared as five
// longs because the C front end sizes a static struct of function pointers too small.
static unsigned long test_ops[5];
static Q9IOMAN_u16 test_next_path;

//-------------------------------------------------------------------------------------------------
// Function:     test_open
// Description:  Opens any name below "/q9t".
// Parameter:    void *context                    unused
//               const char *path                 unused
//               Q9IOMAN_u16 mode                 unused
//               Q9IOMAN_u16 *backend_path        receives a new backend path number
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_Status test_open(void *context, const char *path, Q9IOMAN_u16 mode,
                                Q9IOMAN_u16 *backend_path)
{
    (void)context;
    (void)path;
    (void)mode;
    test_next_path = (Q9IOMAN_u16)(test_next_path + 1);
    *backend_path = test_next_path;
    return Q9IOMAN_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     test_operate
// Description:  Read and ReadLn copy Q9IOMAN_TEST_TEXT (cut to the buffer size); everything
//               else is not supported.
// Parameter:    void *context                    unused
//               Q9IOMAN_u16 backend_path         unused
//               Q9IOMAN_Operation operation      requested operation
//               Q9IOMAN_u32 arg0                 buffer address
//               Q9IOMAN_u32 arg1                 unused
//               Q9IOMAN_u32 arg2                 buffer size
//               Q9IOMAN_Result *result           receives the byte count
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK or Q9IOMAN_E_UNSUPPORTED_OPERATION
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_Status test_operate(void *context, Q9IOMAN_u16 backend_path,
                                   Q9IOMAN_Operation operation, Q9IOMAN_u32 arg0,
                                   Q9IOMAN_u32 arg1, Q9IOMAN_u32 arg2, Q9IOMAN_Result *result)
{
    const char *src = Q9IOMAN_TEST_TEXT;
    unsigned char *dst = (unsigned char *)(Q9IOMAN_Addr)arg0;
    Q9IOMAN_u32 n;

    (void)context;
    (void)backend_path;
    (void)arg1;
    if (operation != Q9IOMAN_OP_READ && operation != Q9IOMAN_OP_READ_LINE)
        return Q9IOMAN_E_UNSUPPORTED_OPERATION;
    for (n = 0; n < arg2 && src[n] != 0; ++n)
        dst[n] = (unsigned char)src[n];
    result->value = 0;
    result->transferred = n;
    return Q9IOMAN_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     test_close
// Description:  Closes a test path.
// Parameter:    void *context                    unused
//               Q9IOMAN_u16 backend_path         unused
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_Status test_close(void *context, Q9IOMAN_u16 backend_path)
{
    (void)context;
    (void)backend_path;
    return Q9IOMAN_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_test_init
// Description:  Installs the test services and registers the "/q9t" backend.
// Parameter:    Q9IOMAN_Manager *manager         resident manager
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK or the failing status
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_68k_test_init(Q9IOMAN_Manager *manager)
{
    Q9IOMAN_BackendOps *ops = (Q9IOMAN_BackendOps *)test_ops;

    if (q9ioman_68k_test_install() != 0)
        return Q9IOMAN_E_REGISTRY_FULL;
    ops->open = test_open;
    ops->operate = test_operate;
    ops->close = test_close;
    ops->create = 0;
    ops->name_operation = 0;
    return q9ioman_register_backend(manager, "/q9t", ops, 0);
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_test_bind
// Description:  Service $75: binds the device named by A0, reports and releases the binding.
//               Out: A1/A2/A3 = descriptor/file manager/driver, D2 = file manager open entry,
//               D3 = driver init entry, D4 = driver static size, D5 = port address.
// Parameter:    unsigned char *frame             caller's register frame
// Return:       Q9IOMAN_u32                      0 or the Q9 error number
//-------------------------------------------------------------------------------------------------
Q9IOMAN_u32 q9ioman_68k_test_bind(unsigned char *frame)
{
    Q9IOMAN_DeviceBinding b;
    Q9IOMAN_DeviceDesc desc;
    Q9IOMAN_ManagerEntries me;
    Q9IOMAN_DriverEntries de;
    Q9IOMAN_u16 error;
    const char *name;

    error = 0;
    name = (const char *)(Q9IOMAN_Addr)q9ioman_frame_read32(frame, Q9IOMAN_R_A0);
    if (q9ioman_68k_bind(name, &b, &desc, &me, &de, &error) != Q9IOMAN_OK)
        return error != 0 ? error : Q9_ERR_PARAM;
    q9ioman_frame_write32(frame, Q9IOMAN_R_A1, (Q9IOMAN_u32)b.descriptor);
    q9ioman_frame_write32(frame, Q9IOMAN_R_A2, (Q9IOMAN_u32)b.manager);
    q9ioman_frame_write32(frame, Q9IOMAN_R_A3, (Q9IOMAN_u32)b.driver);
    q9ioman_frame_write32(frame, Q9IOMAN_R_D2, me.entry[1]);
    q9ioman_frame_write32(frame, Q9IOMAN_R_D3, de.entry[0]);
    q9ioman_frame_write32(frame, Q9IOMAN_R_D4, de.static_size);
    q9ioman_frame_write32(frame, Q9IOMAN_R_D5, desc.port);
    q9ioman_68k_unbind(&b);
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_test_attach
// Description:  Service $76: attaches the device named by A0 with mode D0.b.
//               Out: A2 = table entry, D2 = user count, D3 = static storage.
// Parameter:    unsigned char *frame             caller's register frame
// Return:       Q9IOMAN_u32                      0 or the Q9 error number
//-------------------------------------------------------------------------------------------------
Q9IOMAN_u32 q9ioman_68k_test_attach(unsigned char *frame)
{
    Q9IOMAN_DevEntry *e;
    Q9IOMAN_u16 error;
    Q9IOMAN_u16 mode;
    const char *name;

    e = 0;
    error = 0;
    name = (const char *)(Q9IOMAN_Addr)q9ioman_frame_read32(frame, Q9IOMAN_R_A0);
    mode = (Q9IOMAN_u16)(q9ioman_frame_read32(frame, Q9IOMAN_R_D0) & 0xffUL);
    if (q9ioman_68k_attach(q9ioman_68k_devices(), q9ioman_68k_device_count(), name, mode,
                           (Q9IOMAN_Addr)frame, &e, &error) != Q9IOMAN_OK)
        return error != 0 ? error : Q9_ERR_PARAM;
    q9ioman_frame_write32(frame, Q9IOMAN_R_A2, (Q9IOMAN_u32)(Q9IOMAN_Addr)e);
    q9ioman_frame_write32(frame, Q9IOMAN_R_D2, e->users);
    q9ioman_frame_write32(frame, Q9IOMAN_R_D3, (Q9IOMAN_u32)e->statics);
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_test_detach
// Description:  Service $77: detaches the table entry in A2. Out: D2 = user count afterwards
//               (0 = device released).
// Parameter:    unsigned char *frame             caller's register frame
// Return:       Q9IOMAN_u32                      0 or the Q9 error number
//-------------------------------------------------------------------------------------------------
Q9IOMAN_u32 q9ioman_68k_test_detach(unsigned char *frame)
{
    Q9IOMAN_DevEntry *e;
    Q9IOMAN_u16 error;

    error = 0;
    e = (Q9IOMAN_DevEntry *)(Q9IOMAN_Addr)q9ioman_frame_read32(frame, Q9IOMAN_R_A2);
    if (q9ioman_68k_detach(q9ioman_68k_devices(), q9ioman_68k_device_count(), e,
                           (Q9IOMAN_Addr)frame, &error) != Q9IOMAN_OK)
        return error != 0 ? error : Q9_ERR_PARAM;
    q9ioman_frame_write32(frame, Q9IOMAN_R_D2, e->users);
    return 0;
}

#else

typedef int q9ioman_68k_test_unused;    // keeps the translation unit non-empty

#endif
