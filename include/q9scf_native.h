/* Native request interface between IOMan, SCF and character drivers. */
#ifndef Q9_SCF_NATIVE_H
#define Q9_SCF_NATIVE_H
#include "q9char.h"
#include "q9scf_options.h"
#define Q9A_CHAR_STATE_SIZE 4096U
#define Q9A_IO_STATE_SIZE 32768U
#define Q9A_SCF_STATE_SIZE 65536U
/* GetStat codes between IOMan and SCF, above the 16-bit codes of programs.
 * SIGNAL moves waiting input to the type-ahead buffer and returns the signal of an
 * interrupt or quit character, else 0. AHEAD counts that buffer, FLUSH empties it. */
enum q9a_scf_internal { Q9A_SCF_SIGNAL = 0x10001, Q9A_SCF_AHEAD, Q9A_SCF_FLUSH };
struct q9a_file_ops {
    uint32_t abi;
    int (*open)(void *, unsigned int, unsigned int);
    int (*read)(void *, unsigned int, void *, unsigned int, int);
    int (*write)(void *, unsigned int, const void *, unsigned int, int);
    int (*close)(void *, unsigned int);
    void (*cancel)(void *, unsigned int);
    int (*getstat)(void *, unsigned int, unsigned int, void *, size_t);
    int (*setstat)(void *, unsigned int, unsigned int, const void *, size_t);
};
typedef int (*q9a_scf_init)(void *, size_t, const struct q9a_char_ops *, const struct q9a_scf_path_options *, const struct q9a_scf_lu_options *, struct q9a_file_ops *);
#endif
