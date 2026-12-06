/*-------------------------------------------------------------------------------------------------
 * File:         q9k_module.h
 *
 * Description:  Portable Q9-System little-endian module header validation and initialized-data
 *               relocation primitives shared by kernel_x86 and kernel_arm64. All reads and
 *               writes are byte-wise and bounds-checked.
 *
 *               Target sync word: defaults to 0x4AFC (x86); override via Q9K_MODULE_SYNC (or
 *               the legacy alias Q9X_MODULE_SYNC, e.g. 0xFF79 on ARM64). Supports both external
 *               and header-only linkage (see q9k_base.h).
 * Owner:        afoe / gud
 * Version:      0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version                                                          | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

#ifndef Q9K_MODULE_H
#define Q9K_MODULE_H

#include "q9k_base.h"

/* Standard little-endian Q9 common module header (mh_com, 88 bytes). */
#define Q9K_MODULE_HEADER_SIZE 0x58U
#ifndef Q9K_MODULE_SYNC
#ifdef Q9X_MODULE_SYNC
#define Q9K_MODULE_SYNC        Q9X_MODULE_SYNC
#else
#define Q9K_MODULE_SYNC        0x4AFCU
#endif
#endif
#define Q9K_MODULE_PARITY_OK   0xFFFFU  /* XOR over all 44 header words */

/* Byte offsets inside the little-endian common module header. */
#define Q9K_MH_SYNC    0x00U   /* u16 architecture sync word */
#define Q9K_MH_SYSREV  0x02U   /* u16 system revision */
#define Q9K_MH_SIZE    0x04U   /* u32 module size */
#define Q9K_MH_OWNER   0x08U   /* u32 owner group.user */
#define Q9K_MH_NAME    0x0CU   /* u32 offset to module name */
#define Q9K_MH_ACCESS  0x10U   /* u16 access permissions */
#define Q9K_MH_TYLAN   0x12U   /* u16 type (high byte) / language (low) */
#define Q9K_MH_ATTREV  0x14U   /* u16 attributes (high) / revision (low) */
#define Q9K_MH_EDIT    0x16U   /* u16 edition */
#define Q9K_MH_EXEC    0x24U   /* u32 offset to execution entry */
#define Q9K_MH_EXCPT   0x28U   /* u32 offset to exception entry */
#define Q9K_MH_DATA    0x2CU   /* u32 static data size */
#define Q9K_MH_STACK   0x30U   /* u32 stack size */
#define Q9K_MH_IDATA   0x34U   /* u32 offset to initialized data */
#define Q9K_MH_IDREF   0x38U   /* u32 offset to data reference lists */
#define Q9K_MH_INIT    0x3CU   /* u32 offset to trap init routine */
#define Q9K_MH_TERM    0x40U   /* u32 offset to trap term routine */
#define Q9K_MH_DBIAS   0x44U   /* u32 bias added to the static data pointer */
#define Q9K_MH_PARITY  0x56U   /* u16 header parity (~XOR of words 0..42) */

/* Module attribute flags (high byte of attrev). */
#define Q9K_MA_SUPSTAT    0x20U  /* module runs in system state */

/* Module type codes (high byte of tylan). */
#define Q9K_MT_ANY        0x00U  /* wildcard for directory searches */
#define Q9K_MT_PROGRAM    0x01U  /* program module */
#define Q9K_MT_SUBROUTINE 0x02U  /* subroutine library (Q$Slink) */
#define Q9K_MT_DATA       0x04U  /* data module */
#define Q9K_MT_TRAPLIB    0x0BU  /* trap handler (Q$Tlink) */
#define Q9K_MT_SYSTEM     0x0CU  /* system module (kernel) */
#define Q9K_MT_FILEMAN    0x0DU  /* file manager */
#define Q9K_MT_DRIVER     0x0EU  /* device driver */
#define Q9K_MT_DESCRIPTOR 0x0FU  /* device descriptor */

enum Q9K_ModuleError {
    Q9K_MODULE_OK = 0,
    Q9K_MODULE_BAD_ARGUMENT,
    Q9K_MODULE_TOO_SMALL,
    Q9K_MODULE_BAD_SYNC,
    Q9K_MODULE_BAD_SIZE,
    Q9K_MODULE_BAD_NAME,
    Q9K_MODULE_BAD_PARITY,
    Q9K_MODULE_BAD_OFFSET,
    Q9K_MODULE_BAD_RELOCATION
};

/* Decoded header fields of a validated little-endian module. */
typedef struct Q9K_ModuleInfo {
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
} Q9K_ModuleInfo;

/* Validate header, offsets and header parity, and decode header fields. */
Q9K_API enum Q9K_ModuleError q9k_module_validate(const uint8_t *module,
                                                 uint32_t available_size,
                                                 Q9K_ModuleInfo *info);

/* Return the absolute entry address after loading a module at load_address. */
Q9K_API uint32_t q9k_module_entry(const uint8_t *module, uint32_t load_address);

/* Return non-zero when the module carries initialized-data/relocation tables. */
Q9K_API int q9k_module_requires_relocation(const Q9K_ModuleInfo *info);

/* Initialize static data area and apply both terminated relocation lists. */
Q9K_API enum Q9K_ModuleError q9k_module_init_data(const uint8_t *module,
                                                  uint32_t module_size,
                                                  uint8_t *data,
                                                  uint32_t data_size,
                                                  uint32_t load_address,
                                                  uint32_t data_address);

/* Copy the NUL-terminated module name into destination. */
Q9K_API enum Q9K_ModuleError q9k_module_name(const uint8_t *module,
                                             uint32_t available_size,
                                             char *destination,
                                             uint32_t destination_size);

#ifdef Q9K_HEADER_ONLY
#include "q9k_module.c"
#endif

#endif /* Q9K_MODULE_H */
