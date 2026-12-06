//-------------------------------------------------------------------------------------------------
// File:         q9x86_module.c
//
// Description:  Q9/x86 module header validation and relocation translation unit: compiles the
//               shared kernel_common/q9k_module.c implementation with external linkage.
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
// 26-12-06| 0.11| Use kernel_common for little-endian access and header parity             | gud
// 26-12-06| 0.12| Compile shared kernel_common/q9k_module.c implementation                 | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_module.h"
#include "../kernel_common/q9k_module.c"
