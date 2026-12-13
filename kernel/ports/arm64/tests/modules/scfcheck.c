#include "../../../../../lib/q9rt/native/programs/user.h"
int q9a_program(const char *args)
{
    (void)args;
    if (call(Q9A_I_OPEN, (uintptr_t)"/TERM", 1).value != 3) return 1;
    char bytes[32];
    put("scfcheck ready\r\n");
    if (call3(Q9A_I_READLN, 3, (uintptr_t)bytes, sizeof(bytes)).value != 4 ||
        bytes[0] != 'a' || bytes[1] != 'c' || bytes[2] != 'd' || bytes[3] != 13) return 2;
    if (call(Q9A_I_CLOSE, 3, 0).value) return 3;
    if (call3(Q9A_I_WRITLN, 1, (uintptr_t)"SCF line\rignored", 16).value != 9) return 4;
    /* Open a write-only terminal and verify the core checks mode before SCF. */
    if (call(Q9A_I_OPEN, (uintptr_t)"/term", 2).value != 3 ||
        call3(Q9A_I_READ, 3, (uintptr_t)bytes, 1).value != -203 ||
        call(Q9A_I_CLOSE, 3, 0).value) return 5;
    put("SCF readln/writeln and mode checks passed\r\n");
    return 0;
}
