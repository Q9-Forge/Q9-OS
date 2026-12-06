//-------------------------------------------------------------------------------------------------
// File:         q9x86_module.h
//
// Description:  Q9/x86 module header validation and initialized-data relocation primitives
//               (compatibility facade forwarding to kernel_common/q9k_module.h).
// Owner:        cla / afoe
// Version:      0.13
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-25| 0.11| Named constants instead of numbers                                       | cla
// 26-11-27| 0.12| Module type of data modules (Q9X_MT_DATA)                                | afoe
// 26-12-06| 0.13| Forward Q9X_Module* constants, types and API to kernel_common/q9k_module | gud
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9X86_MODULE_H
#define Q9X86_MODULE_H

#include "../kernel_common/q9k_module.h"

#define Q9X_MODULE_HEADER_SIZE     Q9K_MODULE_HEADER_SIZE
#ifndef Q9X_MODULE_SYNC
#define Q9X_MODULE_SYNC            Q9K_MODULE_SYNC
#endif
#define Q9X_MODULE_PARITY_OK       Q9K_MODULE_PARITY_OK

#define Q9X_MH_SYNC                Q9K_MH_SYNC
#define Q9X_MH_SYSREV              Q9K_MH_SYSREV
#define Q9X_MH_SIZE                Q9K_MH_SIZE
#define Q9X_MH_OWNER               Q9K_MH_OWNER
#define Q9X_MH_NAME                Q9K_MH_NAME
#define Q9X_MH_ACCESS              Q9K_MH_ACCESS
#define Q9X_MH_TYLAN               Q9K_MH_TYLAN
#define Q9X_MH_ATTREV              Q9K_MH_ATTREV
#define Q9X_MH_EDIT                Q9K_MH_EDIT
#define Q9X_MH_EXEC                Q9K_MH_EXEC
#define Q9X_MH_EXCPT               Q9K_MH_EXCPT
#define Q9X_MH_DATA                Q9K_MH_DATA
#define Q9X_MH_STACK               Q9K_MH_STACK
#define Q9X_MH_IDATA               Q9K_MH_IDATA
#define Q9X_MH_IDREF               Q9K_MH_IDREF
#define Q9X_MH_INIT                Q9K_MH_INIT
#define Q9X_MH_TERM                Q9K_MH_TERM
#define Q9X_MH_DBIAS               Q9K_MH_DBIAS
#define Q9X_MH_PARITY              Q9K_MH_PARITY
#define Q9X_MA_SUPSTAT             Q9K_MA_SUPSTAT

#define Q9X_MT_ANY                 Q9K_MT_ANY
#define Q9X_MT_PROGRAM             Q9K_MT_PROGRAM
#define Q9X_MT_SUBROUTINE          Q9K_MT_SUBROUTINE
#define Q9X_MT_DATA                Q9K_MT_DATA
#define Q9X_MT_TRAPLIB             Q9K_MT_TRAPLIB
#define Q9X_MT_DESCRIPTOR          Q9K_MT_DESCRIPTOR
#define Q9X_MT_DRIVER              Q9K_MT_DRIVER
#define Q9X_MT_FILEMAN             Q9K_MT_FILEMAN
#define Q9X_MT_SYSTEM              Q9K_MT_SYSTEM

#define Q9X_ModuleError            Q9K_ModuleError
#define Q9X_MODULE_OK              Q9K_MODULE_OK
#define Q9X_MODULE_BAD_ARGUMENT    Q9K_MODULE_BAD_ARGUMENT
#define Q9X_MODULE_TOO_SMALL       Q9K_MODULE_TOO_SMALL
#define Q9X_MODULE_BAD_SYNC        Q9K_MODULE_BAD_SYNC
#define Q9X_MODULE_BAD_SIZE        Q9K_MODULE_BAD_SIZE
#define Q9X_MODULE_BAD_NAME        Q9K_MODULE_BAD_NAME
#define Q9X_MODULE_BAD_PARITY      Q9K_MODULE_BAD_PARITY
#define Q9X_MODULE_BAD_OFFSET      Q9K_MODULE_BAD_OFFSET
#define Q9X_MODULE_BAD_RELOCATION  Q9K_MODULE_BAD_RELOCATION

typedef Q9K_ModuleInfo Q9X_ModuleInfo;

#define Q9X_ValidateModule            q9k_module_validate
#define Q9X_ModuleEntry               q9k_module_entry
#define Q9X_ModuleRequiresRelocation  q9k_module_requires_relocation
#define Q9X_ApplyRelocations          q9k_module_init_data
#define Q9X_ModuleName                q9k_module_name

#endif /* Q9X86_MODULE_H */
