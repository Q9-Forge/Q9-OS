/* Terminal byte sequences, low byte first. Both keyboard transports use
 * HID usage numbers here. The PC controller translates its scan codes. */
#ifndef Q9_KEYS_H
#define Q9_KEYS_H
static inline unsigned q9_keyboard_bytes(unsigned usage, int numeric)
{
    if (usage >= 89 && usage <= 99) {
        if (numeric) return "1234567890."[usage-89];
        static const unsigned char nav[] = {77,81,78,80,0,79,74,82,75,73,76};
        usage = nav[usage-89];
    }
    if (usage >= 84 && usage <= 88) return "/*-+\r"[usage-84];
    if (usage == 103) return '=';
    if (usage < 73 || usage > 82) return 0;
    unsigned final = "2H53F6CDBA"[usage-73];
    return 27U | ('['<<8) | (final<<16) | (final <= '9' ? '~'<<24 : 0);
}
#endif
