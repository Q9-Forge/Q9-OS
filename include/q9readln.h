/* Optional interactive I$ReadLn edition. No pointers or persistent path
 * settings. The caller supplies its own history, newest record first. */
#ifndef Q9_READLN_H
#define Q9_READLN_H
#include <stdint.h>
#define Q9_READLN_EDIT 2U
#define Q9_LINE_SIZE 256
struct q9_line {
    char text[Q9_LINE_SIZE];
    char draft[Q9_LINE_SIZE];
    uint8_t length, cursor, escape, recall, complete;
    /* Each record is a nonzero length byte followed by printable bytes.
       A zero length ends the list. The entire request fits one native I/O. */
    unsigned char history[3300];
};
#endif
