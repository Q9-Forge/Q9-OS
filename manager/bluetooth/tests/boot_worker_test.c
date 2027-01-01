#include "q9rt.h"

int q9a_program(const char *args)
{
    (void)args;
    int file = q9_create("/dd/SYS/btstarted", Q9_WRITE, 3);
    static const char proof[] = "PASS shared sysgo launched Bluetooth worker\r";
    if (file < 0) return Q9_ERR_BMID;
    int size = q9_write(file, proof, sizeof(proof) - 1);
    return q9_close(file) || size != sizeof(proof) - 1 ? Q9_ERR_BMID : 0;
}
