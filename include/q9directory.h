/* Q9 directory records have a high-bit terminated name and a 24-bit id.
 * Each manager enforces its own filename policy before encoding. */
#ifndef Q9_DIRECTORY_H
#define Q9_DIRECTORY_H
#include <stdint.h>
static inline void q9_directory_record(uint8_t *record, const char *name, unsigned length, uint32_t id)
{
    if (length > 29) length = 29;
    for (unsigned i = 0; i < 29; ++i)
        record[i] = i < length ? (uint8_t)name[i] : 0;
    if (length) record[length-1] |= 128;
    record[29] = (uint8_t)(id >> 16);
    record[30] = (uint8_t)(id >> 8);
    record[31] = (uint8_t)id;
}
#endif
