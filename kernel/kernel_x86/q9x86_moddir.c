//-------------------------------------------------------------------------------------------------
// File:         q9x86_moddir.c
//
// Description:  Q9/x86 module directory translation unit: compiles the shared
//               kernel_common/q9k_moddir.c implementation with external linkage.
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
// 26-12-06| 0.12| Delegate case-insensitive name compare and name_char to q9k_string       | gud
// 26-12-06| 0.13| Compile shared kernel_common/q9k_moddir.c implementation                 | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_moddir.h"
#include "../kernel_common/q9k_moddir.c"
