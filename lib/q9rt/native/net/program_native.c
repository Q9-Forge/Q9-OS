//-------------------------------------------------------------------------------------------------
// File:        program_native.c
//
// Description: Start a network program written for the parameter-block entry (q9_main) on the
//              64-bit systems. Only the fields those programs read are filled in.
// Owner:       afoe / cla
// Version:     0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-30| 0.10| Initial version                                                          | cla
//---------+-----+--------------------------------------------------------------------------+------
#include <programs/user.h>
#include "q9rt.h"

//-------------------------------------------------------------------------------------------------
// Function:    q9_main_native
// Description: Build the start record and run the program.
// Parameter:   const char *params                      command line, ends with CR or size
//              uint32_t size                           length of the command line
// Return:      int32_t                                 exit status of the program
//-------------------------------------------------------------------------------------------------
int32_t q9_main_native(const char *params,uint32_t size)
{
    struct q9a_identity id={0};
    if(call(Q9A_ID,(uintptr_t)&id,0).value<0) return Q9_ERR_PERMIT;
    const Q9X_ForkParam start={.proc_id=id.pid,.owner=id.owner,.priority=id.priority,
                               .params=params,.param_size=size};
    return q9_main(NULL,&start);
}
