//-------------------------------------------------------------------------------------------------
// File:         q9null.c
//
// Description:  Null driver of the Q9-System (module null): the device behind pipes and /nil. Reads
//               end at once, writes are accepted and discarded. Entered through
//               q9null_68k_entry.a as q9null_entry().
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-26| 0.10| Initial version in Q9-OS                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------

#define Q9_ERR_EOF      211         // end of file
#define Q9_ERR_UNKSVC   208         // unknown status code

// Driver entry numbers (q9null_68k_entry.a)
#define OP_INIT         0
#define OP_READ         1
#define OP_WRITE        2
#define OP_GETSTAT      3
#define OP_SETSTAT      4
#define OP_TERM         5

#define SS_OPT          0           // status code: path options

//-------------------------------------------------------------------------------------------------
// Function:     q9null_entry
// Description:  Driver entry: Read reports end of file, GetStat/SetStat accept only SS_OPT,
//               everything else succeeds.
// Parameter:    long op                          entry number (OP_*)
//               long code                        status code for GetStat/SetStat
// Return:       long                             0, or the negated error number
//-------------------------------------------------------------------------------------------------
long q9null_entry(long op, long code)
{
    if (op == OP_READ) {
        return -(long)Q9_ERR_EOF;
    }
    if (op == OP_GETSTAT || op == OP_SETSTAT) {
        if ((code & 0xffff) == SS_OPT) {
            return 0;
        }
        return -(long)Q9_ERR_UNKSVC;
    }
    return 0;
}
