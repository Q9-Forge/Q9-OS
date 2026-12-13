//-------------------------------------------------------------------------------------------------
// File:         q9module_32.h
//
// Description:  Module format for the Q9 32-bit parameter-block ABI: the common module header of every
//               module (programs, libraries, system modules, file managers, drivers, device
//               descriptors, data modules), module types, languages, attributes, access
//               permissions and the constants of the header check. Layouts and numbers are part
//               of the Q9 interface and must not change; the offset checks guard them.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version                                                          | cla
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9MODULE_32_H
#define Q9MODULE_32_H

#include <stdint.h>

// Owner of a module, path or process: group and user number.
typedef union {
    uint32_t value;                     // both numbers in one word
    struct {
        uint16_t group;
        uint16_t user;
    } gu;
} Q9_Owner;

// ---- header check -----------------------------------------------------------------------------

#ifdef Q9_ARCH_XTENSA
#define Q9_MOD_SYNC      0x5854U
#else
#define Q9_MOD_SYNC      0x4AFCU        // first word of every x86 module
#endif
#define Q9_MOD_REVISION  2U             // module format revision (sysrev field)
#define Q9_MOD_CRC_POLY  0x800FE3U      // CRC polynomial; a valid module leaves this remainder
#define Q9_MOD_PARITY_SIZE 0x56U        // header bytes covered by the parity word

// ---- module header ----------------------------------------------------------------------------

// Common header at the start of every module. All offsets are relative to the module start.
typedef struct Q9_ModuleHeader {
    uint16_t sync;                      // Q9_MOD_SYNC
    uint16_t sysrev;                    // Q9_MOD_REVISION
    uint32_t size;                      // module size in bytes, CRC included
    Q9_Owner owner;                     // group/user of the creator
    uint32_t name;                      // offset of the module name
    uint16_t access;                    // Q9_MP_* permissions
    uint16_t type_lang;                 // type (high byte, Q9_MT_*), language (low, Q9_ML_*)
    uint16_t attr_rev;                  // attributes (high byte, Q9_MA_*), revision (low)
    uint16_t edition;                   // edition
    uint32_t needs;                     // hardware requirements (reserved)
    uint32_t share;                     // offset of shared data; file managers: dispatch table
                                        // in the static storage
    uint32_t symbol;                    // offset of the symbol table
    uint32_t exec;                      // offset of the execution entry; device descriptors:
                                        // offset of the device constants (Q9_DevDesc)
    uint32_t excpt;                     // offset of the exception entry
    uint32_t data;                      // size of the static storage
    uint32_t stack;                     // stack size
    uint32_t idata;                     // offset of the initialized data
    uint32_t idref;                     // offset of the data reference lists
    uint32_t init;                      // offset of the initialization routine
    uint32_t term;                      // offset of the termination routine
    uint32_t dbias;                     // bias added to the static data pointer
    uint32_t cbias;                     // bias of the code area
    uint16_t ident;                     // code for module identification tools
    uint8_t spare[8];                   // reserved
    uint16_t parity;                    // one's complement of the XOR of the words before it
} Q9_ModuleHeader;

// Builds the attr_rev field from attributes and revision.
#define Q9_MOD_ATTR_REV(attr, rev)  ((uint16_t)(((attr) << 8) | (rev)))

// ---- module types (high byte of type_lang) ----------------------------------------------------

#define Q9_MT_ANY        0x00U  // wildcard in searches
#define Q9_MT_PROGRAM    0x01U  // program
#define Q9_MT_SUBROUT    0x02U  // subroutine library
#define Q9_MT_MULTI      0x03U  // multi-module
#define Q9_MT_DATA       0x04U  // data module
#define Q9_MT_CDBDATA    0x05U  // configuration data
#define Q9_MT_TRAPLIB    0x0BU  // trap handler library
#define Q9_MT_SYSTEM     0x0CU  // system module
#define Q9_MT_FILEMAN    0x0DU  // file manager
#define Q9_MT_DEVDRVR    0x0EU  // device driver
#define Q9_MT_DEVDESC    0x0FU  // device descriptor
#define Q9_MT_MASK       0xFF00U        // type part of type_lang

// ---- languages (low byte of type_lang) --------------------------------------------------------

#define Q9_ML_ANY        0U
#define Q9_ML_OBJECT     1U     // machine code
#define Q9_ML_ICODE      2U     // intermediate code
#define Q9_ML_PCODE      3U     // P-code
#define Q9_ML_CCODE      4U     // C intermediate code
#define Q9_ML_CBLCODE    5U     // COBOL intermediate code
#define Q9_ML_FRTNCODE   6U     // FORTRAN intermediate code
#define Q9_ML_MASK       0x00FFU        // language part of type_lang

// ---- attributes (high byte of attr_rev) -------------------------------------------------------

#define Q9_MA_REENT      0x80U  // re-entrant
#define Q9_MA_GHOST      0x40U  // stays in memory when unused
#define Q9_MA_SUPER      0x20U  // runs in system state
#define Q9_MA_MASK       0xFF00U        // attribute part of attr_rev
#define Q9_MR_MASK       0x00FFU        // revision part of attr_rev

// ---- access permissions (access) --------------------------------------------------------------

#define Q9_MP_OWNER_READ   0x0001U
#define Q9_MP_OWNER_WRITE  0x0002U
#define Q9_MP_OWNER_EXEC   0x0004U
#define Q9_MP_GROUP_READ   0x0010U
#define Q9_MP_GROUP_WRITE  0x0020U
#define Q9_MP_GROUP_EXEC   0x0040U
#define Q9_MP_WORLD_READ   0x0100U
#define Q9_MP_WORLD_WRITE  0x0200U
#define Q9_MP_WORLD_EXEC   0x0400U
#define Q9_MP_WORLD_ACCESS 0x0777U      // read, write and execute for everyone
#define Q9_MP_OWNER_MASK   0x000FU
#define Q9_MP_GROUP_MASK   0x00F0U
#define Q9_MP_WORLD_MASK   0x0F00U
#define Q9_MP_SYSTM_MASK   0xF000U

// ---- subroutine library numbers (Q$Slink) -----------------------------------------------------

// 0..9 are reserved for the system, 10..15 for users.
#define Q9_SLIB_CSL      0U     // C shared library
#define Q9_SLIB_PCI      2U     // PCI library
#define Q9_SLIB_MAUI     8U     // graphics library
#define Q9_SLIB_NETDB    9U     // network database library

// ---- layout checks (the 32-bit parameter-block ABI) ---------------------------------------------------------------

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L && UINTPTR_MAX == UINT32_MAX
#include <stddef.h>
#define Q9MOD_AT(f, o) _Static_assert(offsetof(Q9_ModuleHeader, f) == (o), "header." #f " at " #o)
Q9MOD_AT(size, 0x04); Q9MOD_AT(owner, 0x08); Q9MOD_AT(name, 0x0C); Q9MOD_AT(access, 0x10);
Q9MOD_AT(type_lang, 0x12); Q9MOD_AT(attr_rev, 0x14); Q9MOD_AT(edition, 0x16);
Q9MOD_AT(share, 0x1C); Q9MOD_AT(exec, 0x24); Q9MOD_AT(data, 0x2C); Q9MOD_AT(idata, 0x34);
Q9MOD_AT(idref, 0x38); Q9MOD_AT(init, 0x3C); Q9MOD_AT(term, 0x40); Q9MOD_AT(dbias, 0x44);
Q9MOD_AT(cbias, 0x48); Q9MOD_AT(ident, 0x4C); Q9MOD_AT(spare, 0x4E);
Q9MOD_AT(parity, Q9_MOD_PARITY_SIZE);
_Static_assert(sizeof(Q9_ModuleHeader) == 0x58, "module header size");
#undef Q9MOD_AT
#endif

#endif
