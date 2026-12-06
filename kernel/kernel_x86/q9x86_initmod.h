//-------------------------------------------------------------------------------------------------
// File:         q9x86_initmod.h
//
// Description:  Reader for the Q9 "init" configuration module (compatibility facade forwarding
//               to kernel_common/q9k_initmod.h).
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-12-06| 0.11| Forward Q9X_Init* types and API to kernel_common/q9k_initmod.h           | gud
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9X86_INITMOD_H
#define Q9X86_INITMOD_H

#include "q9x86_module.h"
#include "../kernel_common/q9k_initmod.h"

#define Q9X_INIT_MODULE_NAME Q9K_INIT_MODULE_NAME

typedef Q9K_InitConfig Q9X_InitConfig;

#define Q9X_InitParse q9k_initmod_parse

#endif /* Q9X86_INITMOD_H */
