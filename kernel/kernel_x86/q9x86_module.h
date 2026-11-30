//-------------------------------------------------------------------------------------------------
// File:         q9x86_module.h
//
// Description:  Q9/x86 module header validation and initialized-data relocation primitives (raw
//               byte access, host-testable).
// Owner:        cla / afoe
// Version:      0.12
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-25| 0.11| Named constants instead of numbers                                       | cla
// 26-11-27| 0.12| Module type of data modules (Q9X_MT_DATA)                               | afoe
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9X86_MODULE_H
#define Q9X86_MODULE_H

#include <stdint.h>

/*
 * The loader works on raw bytes deliberately. A module may be unaligned,
 * and host structs would hide the Q9 little-endian contract.
 */
#define Q9X_MODULE_HEADER_SIZE 0x58U
#ifndef Q9X_MODULE_SYNC
#define Q9X_MODULE_SYNC        0x4AFCU
#endif
#define Q9X_MODULE_PARITY_OK   0xFFFFU  /* XOR over all 44 header words */

/* Byte offsets of the Q9 common module header (mh_com). */
#define Q9X_MH_SYNC    0x00U   /* u16 architecture sync word */
#define Q9X_MH_SYSREV  0x02U   /* u16 system revision */
#define Q9X_MH_SIZE    0x04U   /* u32 module size */
#define Q9X_MH_OWNER   0x08U   /* u32 owner group.user */
#define Q9X_MH_NAME    0x0CU   /* u32 offset to module name */
#define Q9X_MH_ACCESS  0x10U   /* u16 access permissions */
#define Q9X_MH_TYLAN   0x12U   /* u16 type (high byte) / language (low) */
#define Q9X_MH_ATTREV  0x14U   /* u16 attributes (high) / revision (low) */
#define Q9X_MH_EDIT    0x16U   /* u16 edition */
#define Q9X_MH_EXEC    0x24U   /* u32 offset to execution entry */
#define Q9X_MH_EXCPT   0x28U   /* u32 offset to exception entry */
#define Q9X_MH_DATA    0x2CU   /* u32 static data size */
#define Q9X_MH_STACK   0x30U   /* u32 stack size */
#define Q9X_MH_IDATA   0x34U   /* u32 offset to initialized data */
#define Q9X_MH_IDREF   0x38U   /* u32 offset to data reference lists */
#define Q9X_MH_DBIAS   0x44U   /* u32 bias added to the static data pointer */
#define Q9X_MH_PARITY  0x56U   /* u16 header parity (~XOR of words 0..42) */
#define Q9X_MA_SUPSTAT 0x20U    /* attribute: module runs in system state */

/* Module type codes (high byte of header field tylan). */
#define Q9X_MT_ANY     0x00U   /* wildcard for directory searches */
#define Q9X_MT_PROGRAM 0x01U   /* program module */
#define Q9X_MT_SUBROUTINE 0x02U /* subroutine library (Q$Slink) */
#define Q9X_MT_DATA       0x04U /* data module */
#define Q9X_MT_TRAPLIB    0x0BU /* trap handler (Q$Tlink) */
#define Q9X_MH_INIT    0x3CU   /* u32 offset to the init routine (trap handler) */
#define Q9X_MH_TERM    0x40U   /* u32 offset to its term routine */
#define Q9X_MT_DESCRIPTOR 0x0FU /* device descriptor */
#define Q9X_MT_DRIVER  0x0EU   /* device driver */
#define Q9X_MT_FILEMAN 0x0DU   /* file manager */
#define Q9X_MT_SYSTEM  0x0CU   /* system module (kernel) */

enum Q9X_ModuleError {
    Q9X_MODULE_OK = 0,
    Q9X_MODULE_BAD_ARGUMENT,
    Q9X_MODULE_TOO_SMALL,
    Q9X_MODULE_BAD_SYNC,
    Q9X_MODULE_BAD_SIZE,
    Q9X_MODULE_BAD_NAME,
    Q9X_MODULE_BAD_PARITY,
    Q9X_MODULE_BAD_OFFSET,
    Q9X_MODULE_BAD_RELOCATION
};

/* Decoded header fields of a validated module. */
typedef struct {
    uint32_t size;
    uint32_t name_offset;
    uint32_t exec_offset;
    uint32_t data_size;
    uint32_t stack_size;
    uint32_t idata_offset;
    uint32_t idref_offset;
    uint32_t data_bias;
    uint16_t type;
    uint16_t language;
    uint16_t attributes;
    uint16_t revision;
    uint16_t edition;
} Q9X_ModuleInfo;

/* Validate the standard Q9/x86 header and all offsets used by it. */
enum Q9X_ModuleError Q9X_ValidateModule(const uint8_t *module,
                                        uint32_t available_size,
                                        Q9X_ModuleInfo *info);

/* Return the absolute entry address after loading a module at load_address. */
uint32_t Q9X_ModuleEntry(const uint8_t *module, uint32_t load_address);

/* Return non-zero when the module carries initialized-data/relocation tables. */
int Q9X_ModuleRequiresRelocation(const Q9X_ModuleInfo *info);

/*
 * Initialize the Q9/x86 static-data area and apply its two terminated
 * relocation-list families. The first family contains code pointers and uses
 * load_address; the second contains data pointers and uses data_address.
 */
enum Q9X_ModuleError Q9X_ApplyRelocations(const uint8_t *module,
                                          uint32_t module_size,
                                          uint8_t *data,
                                          uint32_t data_size,
                                          uint32_t load_address,
                                          uint32_t data_address);

/* Copy the NUL-terminated module name into caller storage. */
enum Q9X_ModuleError Q9X_ModuleName(const uint8_t *module,
                                    uint32_t available_size,
                                    char *destination,
                                    uint32_t destination_size);

#endif /* Q9X86_MODULE_H */
