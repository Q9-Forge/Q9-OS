// BIOS-only COM1 installer. Run before protected mode while INT 13h is
// available. No sector address comes from the serial peer.
#include "../../../kernel/core/boot_output.h"
#include <stdint.h>

enum { BLOCK = 16384, LIMIT = 240, COM = 0x3f8 };
#define BUFFER ((uint8_t *)0x1000)
#define TICKS (*(volatile uint16_t *)0x46c)

typedef struct {
    uint32_t magic, generation, entry, size;
    uint32_t block_crc[LIMIT];
    uint32_t reserved[11], crc;
} Manifest;
_Static_assert(sizeof(Manifest) == 1024, "two sectors per manifest");

extern int sectors(unsigned lba, unsigned count, unsigned write);
extern int move_block(unsigned index);
extern void display(const char *text);
extern uint32_t loader_entry, module_end, video_request;

static inline void out(unsigned port, uint8_t value)
{
    __asm__ volatile("outb %0,%1" :: "a"(value), "d"((uint16_t)port));
}

static inline uint8_t in(unsigned port)
{
    uint8_t value;
    __asm__ volatile("inb %1,%0" : "=a"(value) : "d"((uint16_t)port));
    return value;
}

static void send(uint8_t c)
{
    for (unsigned i = 0; i < 65536; ++i)
        if (in(COM + 5) & 32) {
            out(COM, c);
            return;
        }
}

#ifndef Q9_INTERNAL
static int receive(uint8_t *p, unsigned count, unsigned ticks)
{
    uint16_t start = TICKS;
    while (count) {
        if (in(COM + 5) & 1) {
            *p++ = in(COM);
            --count;
        } else if ((uint16_t)(TICKS - start) >= ticks) {
            return 0;
        }
    }
    return 1;
}

#endif
static uint32_t checksum(const void *p, unsigned length)
{
    const uint8_t *data = p;
    uint32_t crc = ~0U;
    while (length--) {
        crc ^= *data++;
        for (unsigned n = 0; n < 8; ++n)
            crc = (crc >> 1) ^ ((0U - (crc & 1)) & 0xedb88320U);
    }
    return ~crc;
}

static int valid(const Manifest *m)
{
    return m->magic == 0x31553951 && m->generation &&
           m->size > 0x210000 && m->size <= LIMIT * BLOCK &&
           m->entry >= 0x200000 && m->entry < 0x210000 &&
           m->crc == checksum(m, sizeof(*m) - 4);
}

#ifndef Q9_INTERNAL
static unsigned header(unsigned slot) { return 32 + 8 * slot; }
#endif
static unsigned block(unsigned slot, unsigned i) { return (slot ? 8192 : 64) + i * 32; }
static unsigned blocks(const Manifest *m) { return (m->size + BLOCK - 1) / BLOCK; }

static int read_block(unsigned slot, unsigned i, uint32_t crc)
{
    return sectors(block(slot, i), 32, 0) && checksum(BUFFER, BLOCK) == crc;
}

static int load(unsigned slot, const Manifest *m)
{
    if (!valid(m)) return 0;
    for (unsigned i = 0; i < blocks(m); ++i)
        if (!read_block(slot, i, m->block_crc[i]) || !move_block(i))
            return 0;
    video_request = m->reserved[0];
    loader_entry = m->entry;
    module_end = 0x200000 + m->size;
    return 1;
}

static void copy(void *dest, const void *src)
{
    for (unsigned i = 0; i < sizeof(Manifest); ++i)
        ((uint8_t *)dest)[i] = ((const uint8_t *)src)[i];
}

#ifdef Q9_INTERNAL
/* The MBR run list supplies exactly one manifest and its blocks in order.
 * There is no COM1 update or BIOS write path on an internal disk. */
int serial_boot(void)
{
    Manifest m;
    out(COM + 1, 0);
    out(COM + 3, 0x80);
    out(COM, 1);
    out(COM + 1, 0);
    out(COM + 3, 3);
    out(COM + 2, 7);
    out(COM + 4, 3);
    const char *hello = "Q9BIOS: internal disk\r\n";
    if (Q9_BOOT_DEBUG) while (*hello) send(*hello++);
    if (!sectors(32, 2, 0)) return 0;
    copy(&m, BUFFER);
    return load(0, &m);
}
#else
static int install(unsigned active, const Manifest *current)
{
    unsigned target = active ^ 1;
    Manifest next;
    send('M');
    if (!receive((uint8_t *)&next, sizeof(next), 55) || !valid(&next))
        return 0;
    if (next.reserved[0] == current->reserved[0] &&
        next.size == current->size && next.entry == current->entry &&
        checksum(next.block_crc, sizeof(next.block_crc)) ==
        checksum(current->block_crc, sizeof(current->block_crc)))
        return 1;

    // The active image was checked and loaded before this point. Never
    // modify it. Reuse blocks in either bank before asking the host.
    for (unsigned i = 0; i < blocks(&next); ++i) {
        uint32_t crc = next.block_crc[i];
        if (read_block(target, i, crc)) continue;
        if (!read_block(active, i, crc)) {
            for (unsigned attempt = 0; ; ++attempt) {
                if (attempt == 3) return 0;
                send('B');
                send(i);
                if (receive(BUFFER, BLOCK, 91) && checksum(BUFFER, BLOCK) == crc)
                    break;
            }
        }
        if (!sectors(block(target, i), 32, 1) || !read_block(target, i, crc))
            return 0;
    }

    // Commit last. A torn header fails CRC and leaves the active slot valid.
    next.generation = current->generation + 1;
    if (!next.generation) return 0;
    next.crc = checksum(&next, sizeof(next) - 4);
    copy(BUFFER, &next);
    if (!sectors(header(target), 2, 1) || !sectors(header(target), 2, 0) ||
        !valid((Manifest *)BUFFER) || ((Manifest *)BUFFER)->crc != next.crc)
        return 0;
    if (load(target, &next)) return 1;
    if (!load(active, current)) return -1;
    return 0;
}

int serial_boot(void)
{
    Manifest m[2];
    for (unsigned i = 0; i < 2; ++i) {
        if (sectors(header(i), 2, 0))
            copy(&m[i], BUFFER);
        else
            m[i].magic = 0;
        if (!valid(&m[i])) m[i].generation = 0;
    }
    unsigned active = m[1].generation > m[0].generation;
    if (!load(active, &m[active])) {
        active ^= 1;
        if (!load(active, &m[active])) return 0;
        display("Q9: using previous image\r\n");
    }

    out(COM + 1, 0);
    out(COM + 3, 0x80);
    out(COM, 1);
    out(COM + 1, 0);
    out(COM + 3, 3);
    out(COM + 2, 7);
    out(COM + 4, 3);
    const char *hello = "Q9USB1?\r\n";
    while (*hello) send(*hello++);
    uint32_t answer;
    if (receive((uint8_t *)&answer, 4, 37) && answer == 0x50553951) {
        display("Q9: installing COM1 update...\r\n");
        int result = install(active, &m[active]);
        send(result > 0 ? 'K' : 'E');
        display(result > 0 ? "Q9: verified\r\n" : "Q9: update failed\r\n");
        if (result < 0) return 0;
    }
    return 1;
}

#endif
