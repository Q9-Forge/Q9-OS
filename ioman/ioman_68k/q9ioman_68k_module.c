//-------------------------------------------------------------------------------------------------
// File:         q9ioman_68k_module.c
//
// Description:  Checks and decodes 68k device descriptor, device driver and file manager
//               modules (layouts in q9ioman_68k_module.h). Every offset taken from a module is
//               checked against the module size before it is used.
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

#include "q9ioman_68k_module.h"

//-------------------------------------------------------------------------------------------------
// Function:     mod_be16
// Description:  Reads a big-endian 16-bit value.
// Parameter:    const unsigned char *m           module image
//               Q9IOMAN_u32 at                   byte offset
// Return:       Q9IOMAN_u32                      value
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_u32 mod_be16(const unsigned char *m, Q9IOMAN_u32 at)
{
    return ((Q9IOMAN_u32)m[at] << 8) | (Q9IOMAN_u32)m[at + 1];
}

//-------------------------------------------------------------------------------------------------
// Function:     mod_be32
// Description:  Reads a big-endian 32-bit value.
// Parameter:    const unsigned char *m           module image
//               Q9IOMAN_u32 at                   byte offset
// Return:       Q9IOMAN_u32                      value
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_u32 mod_be32(const unsigned char *m, Q9IOMAN_u32 at)
{
    return (mod_be16(m, at) << 16) | mod_be16(m, at + 2);
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_module_size
// Description:  Returns the size stored in a module header.
// Parameter:    const unsigned char *module      module image
// Return:       Q9IOMAN_u32                      module size in bytes
//-------------------------------------------------------------------------------------------------
Q9IOMAN_u32 q9ioman_68k_module_size(const unsigned char *module)
{
    return mod_be32(module, 4);
}

//-------------------------------------------------------------------------------------------------
// Function:     mod_check_header
// Description:  Checks sync word, module type and that the stored size fits into the readable
//               range and covers the fixed fields of the module kind.
// Parameter:    const unsigned char *m           module image
//               Q9IOMAN_u32 size                 readable bytes at m
//               unsigned char type               expected module type
//               Q9IOMAN_u32 minimum              smallest valid module size
// Return:       Q9IOMAN_u32                      module size, 0 if the header is unusable
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_u32 mod_check_header(const unsigned char *m, Q9IOMAN_u32 size,
                                    unsigned char type, Q9IOMAN_u32 minimum)
{
    Q9IOMAN_u32 msize;

    if (m == 0 || size < 0x30UL || mod_be16(m, 0) != Q9IOMAN_MOD_SYNC)
        return 0;
    msize = mod_be32(m, 4);
    if (msize < minimum || msize > size || m[0x12] != type)
        return 0;
    return msize;
}

//-------------------------------------------------------------------------------------------------
// Function:     mod_name_valid
// Description:  A name offset must point into the module and the name must end with a NUL byte
//               before the module ends; empty names are rejected.
// Parameter:    const unsigned char *m           module image
//               Q9IOMAN_u32 msize                module size
//               Q9IOMAN_u32 at                   name offset
// Return:       int                              1 if valid, else 0
//-------------------------------------------------------------------------------------------------
static int mod_name_valid(const unsigned char *m, Q9IOMAN_u32 msize, Q9IOMAN_u32 at)
{
    Q9IOMAN_u32 i;

    if (at == 0 || at >= msize)
        return 0;
    for (i = at; i < msize; ++i) {
        if (m[i] == 0)
            return i > at;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     mod_entry_valid
// Description:  A code entry must be even and lie inside the module.
// Parameter:    Q9IOMAN_u32 msize                module size
//               Q9IOMAN_u32 at                   entry offset (not 0)
// Return:       int                              1 if valid, else 0
//-------------------------------------------------------------------------------------------------
static int mod_entry_valid(Q9IOMAN_u32 msize, Q9IOMAN_u32 at)
{
    return at < msize && (at & 1UL) == 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_parse_descriptor
// Description:  Checks a device descriptor and copies its fields.
// Parameter:    const unsigned char *module      descriptor image
//               Q9IOMAN_u32 size                 readable bytes (at least the module size)
//               Q9IOMAN_DeviceDesc *out          receives the decoded fields
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK, Q9IOMAN_E_BAD_MODULE or
//                                                Q9IOMAN_E_INVALID_ARGUMENT
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_68k_parse_descriptor(const unsigned char *module, Q9IOMAN_u32 size,
                                            Q9IOMAN_DeviceDesc *out)
{
    Q9IOMAN_u32 msize;
    Q9IOMAN_u32 manager;
    Q9IOMAN_u32 driver;
    Q9IOMAN_u32 devcon;
    Q9IOMAN_u32 options;

    if (out == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;
    msize = mod_check_header(module, size, Q9IOMAN_MT_DESCRIPTOR, 0x49UL);
    if (msize == 0)
        return Q9IOMAN_E_BAD_MODULE;

    manager = mod_be16(module, 0x38);
    driver = mod_be16(module, 0x3a);
    devcon = mod_be16(module, 0x3c);
    options = mod_be16(module, 0x46);
    if (!mod_name_valid(module, msize, manager) || !mod_name_valid(module, msize, driver))
        return Q9IOMAN_E_BAD_MODULE;
    if ((devcon != 0 && devcon >= msize) || 0x48UL + options > msize)
        return Q9IOMAN_E_BAD_MODULE;

    out->port = mod_be32(module, 0x30);
    out->vector = module[0x34];
    out->irq_level = module[0x35];
    out->priority = module[0x36];
    out->mode = module[0x37];
    out->option_size = (Q9IOMAN_u16)options;
    out->options_offset = 0x48UL;
    out->device_type = options != 0 ? module[0x48] : 0;
    out->manager_name_offset = manager;
    out->driver_name_offset = driver;
    out->devcon_offset = devcon;
    return Q9IOMAN_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_driver_entries
// Description:  Checks a device driver and returns its entry table. The table position comes
//               from the module header; init and term are required.
// Parameter:    const unsigned char *module      driver image
//               Q9IOMAN_u32 size                 readable bytes (at least the module size)
//               Q9IOMAN_DriverEntries *out       receives entries and static storage size
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK, Q9IOMAN_E_BAD_MODULE or
//                                                Q9IOMAN_E_INVALID_ARGUMENT
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_68k_driver_entries(const unsigned char *module, Q9IOMAN_u32 size,
                                          Q9IOMAN_DriverEntries *out)
{
    Q9IOMAN_u32 msize;
    Q9IOMAN_u32 table;
    Q9IOMAN_u32 i;
    Q9IOMAN_u32 at;

    if (out == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;
    msize = mod_check_header(module, size, Q9IOMAN_MT_DRIVER, 0x3cUL);
    if (msize == 0)
        return Q9IOMAN_E_BAD_MODULE;
    // The table does not sit at a fixed place: drivers with a longer header put it further
    // back, so its offset is always read from the header.
    table = mod_be32(module, 0x30);
    if (table < 0x3cUL || table > msize || msize - table < 2UL * Q9IOMAN_DRIVER_ENTRIES)
        return Q9IOMAN_E_BAD_MODULE;
    for (i = 0; i < Q9IOMAN_DRIVER_ENTRIES; ++i) {
        at = mod_be16(module, table + 2UL * i);
        if (at != 0 && !mod_entry_valid(msize, at))
            return Q9IOMAN_E_BAD_MODULE;
        out->entry[i] = at;
    }
    if (out->entry[Q9IOMAN_DRV_INIT] == 0 || out->entry[Q9IOMAN_DRV_TERM] == 0)
        return Q9IOMAN_E_BAD_MODULE;
    out->static_size = mod_be32(module, 0x38);
    return Q9IOMAN_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_manager_entries
// Description:  Checks a file manager and returns its entry table. The words of the table are
//               relative to the table; they are converted to offsets from the module start.
// Parameter:    const unsigned char *module      file manager image
//               Q9IOMAN_u32 size                 readable bytes (at least the module size)
//               Q9IOMAN_ManagerEntries *out      receives the 13 entries
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK, Q9IOMAN_E_BAD_MODULE or
//                                                Q9IOMAN_E_INVALID_ARGUMENT
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_68k_manager_entries(const unsigned char *module, Q9IOMAN_u32 size,
                                           Q9IOMAN_ManagerEntries *out)
{
    Q9IOMAN_u32 msize;
    Q9IOMAN_u32 table;
    Q9IOMAN_u32 i;
    Q9IOMAN_u32 word;
    Q9IOMAN_u32 at;

    if (out == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;
    msize = mod_check_header(module, size, Q9IOMAN_MT_FILEMANAGER, 0x34UL);
    if (msize == 0)
        return Q9IOMAN_E_BAD_MODULE;
    table = mod_be32(module, 0x30);
    if (table < 0x34UL || table > msize || msize - table < 2UL * Q9IOMAN_MANAGER_ENTRIES)
        return Q9IOMAN_E_BAD_MODULE;
    for (i = 0; i < Q9IOMAN_MANAGER_ENTRIES; ++i) {
        word = mod_be16(module, table + 2UL * i);
        if (word & 0x8000UL)            // code lies behind the table, never before it
            return Q9IOMAN_E_BAD_MODULE;
        at = word == 0 ? 0 : table + word;
        if (at != 0 && !mod_entry_valid(msize, at))
            return Q9IOMAN_E_BAD_MODULE;
        out->entry[i] = at;
    }
    return Q9IOMAN_OK;
}
