//-------------------------------------------------------------------------------------------------
// File:         q9ioman_68k_module.h
//
// Description:  Layouts of the 68k device descriptor, device driver and file manager modules
//               and the functions that check and decode them. The functions only read module
//               images; linking and memory are handled elsewhere.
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

#ifndef Q9IOMAN_68K_MODULE_H
#define Q9IOMAN_68K_MODULE_H

#include "q9ioman.h"

// Module header (all modules, big endian):
//   $00 sync word $4AFC   $04 module size   $0C name offset   $12 type (high byte), language
// Device descriptor:
//   $30 port address   $34 vector   $35 IRQ level   $36 IRQ priority   $37 device mode
//   $38 file manager name offset   $3A driver name offset   $3C configuration offset
//   $46 size of the initialization table, which starts at $48
// Device driver:
//   $30 offset of the entry table   $38 size of the static storage
//   entry table: 7 words (init, read, write, getstat, setstat, term, error), each an offset
//   from the module start, 0 = no entry
// File manager:
//   $30 offset of the entry table; 13 words (create .. close, service number $83 + index),
//   each an offset from the table start
// Entry points are returned as offsets from the module start, so the code is the same on the
// 32-bit target and on a 64-bit test host; the caller adds the module address.

#define Q9IOMAN_MOD_SYNC        0x4afcU
#define Q9IOMAN_MT_FILEMANAGER  0x0dU
#define Q9IOMAN_MT_DRIVER       0x0eU
#define Q9IOMAN_MT_DESCRIPTOR   0x0fU

#define Q9IOMAN_DRIVER_ENTRIES  7       // init, read, write, getstat, setstat, term, error
#define Q9IOMAN_DRV_INIT        0
#define Q9IOMAN_DRV_TERM        5
#define Q9IOMAN_MANAGER_ENTRIES 13      // create .. close

// Decoded device descriptor.
typedef struct {
    Q9IOMAN_u32 port;
    unsigned char vector;
    unsigned char irq_level;
    unsigned char priority;
    unsigned char mode;
    unsigned char device_type;          // first byte of the initialization table
    Q9IOMAN_u16 option_size;
    Q9IOMAN_u32 options_offset;         // always $48
    Q9IOMAN_u32 manager_name_offset;    // NUL-terminated name inside the module
    Q9IOMAN_u32 driver_name_offset;
    Q9IOMAN_u32 devcon_offset;          // 0 = none
} Q9IOMAN_DeviceDesc;

// Driver entry table (offsets from the module start) and its static storage size.
typedef struct {
    Q9IOMAN_u32 static_size;
    Q9IOMAN_u32 entry[Q9IOMAN_DRIVER_ENTRIES];
} Q9IOMAN_DriverEntries;

// File manager entry table (offsets from the module start).
typedef struct {
    Q9IOMAN_u32 entry[Q9IOMAN_MANAGER_ENTRIES];
} Q9IOMAN_ManagerEntries;

Q9IOMAN_Status q9ioman_68k_parse_descriptor(const unsigned char *module, Q9IOMAN_u32 size,
                                            Q9IOMAN_DeviceDesc *out);
Q9IOMAN_Status q9ioman_68k_driver_entries(const unsigned char *module, Q9IOMAN_u32 size,
                                          Q9IOMAN_DriverEntries *out);
Q9IOMAN_Status q9ioman_68k_manager_entries(const unsigned char *module, Q9IOMAN_u32 size,
                                           Q9IOMAN_ManagerEntries *out);
Q9IOMAN_u32 q9ioman_68k_module_size(const unsigned char *module);

#endif
