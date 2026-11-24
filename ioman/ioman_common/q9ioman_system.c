//-------------------------------------------------------------------------------------------------
// File:         q9ioman_system.c
//
// Description:  Resident manager instance of the Q9 I/O manager module. The module entry
//               initializes it once; later calls find it through q9ioman_system_manager.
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

#include "q9ioman_system.h"

static Q9IOMAN_Manager q9ioman_system_state;
static Q9IOMAN_Path q9ioman_system_paths[Q9IOMAN_SYSTEM_PATH_CAPACITY];
static Q9IOMAN_u16 q9ioman_system_initialized;

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_system_init
// Description:  Initializes the resident manager once; further calls do nothing.
// Parameter:    none
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK or the error of q9ioman_init
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_system_init(void)
{
    Q9IOMAN_Status status;

    if (q9ioman_system_initialized != 0)
        return Q9IOMAN_OK;

    status = q9ioman_init(&q9ioman_system_state, q9ioman_system_paths,
                          Q9IOMAN_SYSTEM_PATH_CAPACITY);
    if (status == Q9IOMAN_OK)
        q9ioman_system_initialized = 1;
    return status;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_system_manager
// Description:  Returns the resident manager.
// Parameter:    none
// Return:       Q9IOMAN_Manager *                manager, or 0 before q9ioman_system_init
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Manager *q9ioman_system_manager(void)
{
    if (q9ioman_system_initialized == 0)
        return 0;
    return &q9ioman_system_state;
}
