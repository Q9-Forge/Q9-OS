//-------------------------------------------------------------------------------------------------
// File:         q9ioman_68k_svctest.c
//
// Description:  Emulator test program for Q$PErr, Q$IODel and Q$IOQu of the I/O manager. Prints
//               one result line per step; the service calls are in
//               q9ioman_68k_svctest.a. Build with the QCC chain like the programs in cmds/
//               (q9_start.r, qclib.l), put it into an image with /dd/SYS/errmsg and run it
//               from the shell. Expected: two "ERROR #000:216" lines (the second followed
//               by the text of errmsg), "iodel scf -209" (module busy), "ioqu self 0".
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-26| 0.10| Initial version                                                          | cla
//---------+-----+--------------------------------------------------------------------------+------

#include <stdio.h>

#define ERR_PNNF    216         // error number printed by Q$PErr
#define MODE_READ   1           // access mode: read

long svct_perr(long path, long code);
long svct_open(char *name, long mode);
long svct_link(char *name);
long svct_iodel(long module);
long svct_ioqu(long pid);
long svct_id(void);

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs the steps.
// Parameter:    -
// Return:       int                              0
//-------------------------------------------------------------------------------------------------
int main(void)
{
    long path;
    long module;

    printf("svct start\n");
    svct_perr(0, ERR_PNNF);
    path = svct_open("/dd/SYS/errmsg", MODE_READ);
    if (path < 0) {
        printf("svct no errmsg %ld\n", -path);
    } else {
        svct_perr(path, ERR_PNNF);
    }
    module = svct_link("scf");
    printf("svct iodel scf %ld\n", svct_iodel(module));
    printf("svct ioqu self %ld\n", svct_ioqu(svct_id()));
    printf("svct done\n");
    return 0;
}
