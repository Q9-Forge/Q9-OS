#ifndef Q9_SELECTOR_H
#define Q9_SELECTOR_H
/* A numbered descriptor template reserves two extra bytes after its name.
 * unit is the first zero-based unit. The low byte gives the exclusive limit.
 * Ordinary descriptors keep the reserved field zero. */
#define Q9_SELECTOR_TAG 0x5300
#endif
