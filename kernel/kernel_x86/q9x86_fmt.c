//-------------------------------------------------------------------------------------------------
// File:         q9x86_fmt.c
//
// Description:  Minimal printf-style formatter translation unit for kernel_x86: compiles the
//               shared kernel_common/q9k_fmt.c implementation with external linkage.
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
// 26-12-06| 0.11| Compile shared kernel_common/q9k_fmt.c implementation                    | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_fmt.h"
#include "../kernel_common/q9k_fmt.c"
