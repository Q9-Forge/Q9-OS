/* Native RBF file manager (manager/rbf/rbf_native/rbffm.c) against a disk image file: partition 1
 * is FAT (must stay untouched), partition 2 holds an RBF volume made by the Q9-Tools rbf tool.
 * Usage: manager-test <disk image> <classic|os9000> */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../../../../include/q9errno.h"
#include "../../../../../include/q9io_abi.h"
#include "../../../../../include/q9block_manager.h"
extern int64_t q9a_driver_dispatch(void *, uint64_t, uintptr_t, uintptr_t);
static unsigned char *image;
static size_t length;
static uint32_t first, total;           /* RBF partition from the MBR */
static uint32_t now;                    /* system clock, 0 = not set */
static uint32_t seconds(void) { return now; }

static int64_t disk(void *state, uint64_t op, uintptr_t a, uintptr_t b)
{
    (void)state; (void)b;
    if (op == Q9D_BLOCK_INFO) { *(struct q9a_block_info *)a = (struct q9a_block_info){length / 512, 512, 0}; return 0; }
    if (op == Q9D_BLOCK_SYNC) return 0;
    struct q9a_block_read *r = (struct q9a_block_read *)a;
    assert(r && r->sector < length / 512);
    if (op == Q9D_BLOCK_READ) { memcpy(r->buffer, image + r->sector * 512, 512); return 0; }
    assert(op == Q9D_BLOCK_WRITE && r->sector >= first && r->sector < first + total);
    memcpy(image + r->sector * 512, r->buffer, 512);
    return 0;
}

static int job(unsigned op, unsigned id, const char *name, unsigned mode, unsigned arg, unsigned value,
               void *data, unsigned count, unsigned *out)
{
    struct q9a_rfm_job j = {.operation = op, .path = id, .name = (char *)name, .mode = mode, .argument = arg,
        .value = value, .data = data, .data_size = count, .count = count, .owner = 0x00010002U};
    assert(!q9a_driver_dispatch(0, Q9D_FILE_JOB, (uintptr_t)&j, sizeof(j)) && j.done);
    if (out) *out = j.value;
    return j.result;
}
#define OPEN(id, name, mode) job(Q9R_OPEN, id, name, mode, 0, 0, 0, 0, 0)
#define CLOSE(id) job(Q9R_CLOSE, id, 0, 0, 0, 0, 0, 0, 0)
#define READ(id, p, n) job(Q9R_READ, id, 0, 0, 0, 0, p, n, 0)
#define WRITE(id, p, n) job(Q9R_WRITE, id, 0, 0, 0, 0, p, n, 0)
#define SEEK(id, pos) job(Q9R_SEEK, id, 0, 0, pos, 0, 0, 0, 0)

static unsigned stat_value(unsigned id, unsigned code)
{
    unsigned v = 0;
    assert(job(Q9R_STATUS, id, 0, 0, code, 0, 0, 0, &v) == 0);
    return v;
}

/* The four OS-9000 time stamps of a file (creation, access, modification, change). */
static void stamps(const char *name, unsigned mode, uint32_t out[4])
{
    unsigned char fd[256];
    assert(OPEN(7, name, mode) == 0);
    assert(job(Q9R_DESCRIPTOR, 7, 0, 0, 0, 0, fd, sizeof(fd), 0) == 0 && CLOSE(7) == 0);
    for (unsigned i = 0; i < 4; ++i) {
        const unsigned char *p = fd + 24 + 4 * i;
        out[i] = p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
    }
}

/* Names in a directory: classic 32-byte or OS-9000 64-byte records. */
static int dir_has(const char *dir, const char *name, int os9000)
{
    unsigned char rec[64];
    unsigned size = os9000 ? 64 : 32, n = (unsigned)strlen(name);
    int found = 0;
    assert(OPEN(5, dir, Q9A_MODE_DIR | 1) == 0);
    while (READ(5, rec, size) == (int)size) {
        if (!rec[0]) continue;
        if (os9000) { if (!strncmp((char *)rec, name, n) && !rec[n]) found = 1; continue; }
        /* classic: the last character carries bit 7 */
        unsigned i = 0;
        while (i < n && (rec[i] & 0x7f) == (unsigned char)name[i] && !!(rec[i] & 0x80) == (i == n - 1)) ++i;
        if (i == n) found = 1;
    }
    assert(CLOSE(5) == 0);
    return found;
}

int main(int argc, char **argv)
{
    assert(argc == 3);
    int os9000 = !strcmp(argv[2], "os9000");
    FILE *f = fopen(argv[1], "rb");
    assert(f && !fseek(f, 0, SEEK_END));
    length = (size_t)ftell(f);
    rewind(f);
    image = malloc(length);
    assert(image && fread(image, 1, length, f) == length);
    fclose(f);
    const unsigned char *p2 = image + 446 + 16;
    first = p2[8] | p2[9] << 8 | p2[10] << 16 | (uint32_t)p2[11] << 24;
    total = p2[12] | p2[13] << 8 | p2[14] << 16 | (uint32_t)p2[15] << 24;

    struct q9_block_manager_config c = {.abi = Q9_BLOCK_MANAGER_ABI, .partition = 2, .mode = 3,
        .device = "/r0", .block = {0, disk}, .seconds = seconds};
    if (!strcmp(argv[2], "fatguard")) {      /* partition 1 is FAT: no RBF, no raw writes */
        c.partition = 1;
        assert(!q9a_driver_dispatch(0, Q9D_START, (uintptr_t)&c, sizeof(c)));
        assert(OPEN(0, "/r0/x", 1) < 0);
        assert(OPEN(0, "/r0@", 3) == -(int)Q9_ERR_PERMIT);
        assert(OPEN(0, "/r0@", 1) == 0 && CLOSE(0) == 0);
        puts("native rbf manager (FAT partition guard): OK");
        return 0;
    }
    assert(!q9a_driver_dispatch(0, Q9D_START, (uintptr_t)&c, sizeof(c)));

    /* read a file of the tree */
    unsigned char buf[8192], back[8192];
    assert(OPEN(0, "/r0/sub/test.txt", 1) == 0);
    assert(stat_value(0, Q9A_SS_SIZE) == 13);
    assert(READ(0, buf, 4096) == 13 && !memcmp(buf, "Hallo OS9000\n", 13));
    assert(READ(0, buf, 4096) == 0);
    assert(CLOSE(0) == 0);
    assert(OPEN(0, "/r0/missing", 1) == -(int)Q9_ERR_PNNF);
    assert(dir_has("/r0", "sub", os9000) && dir_has("/r0/sub", "test.txt", os9000));

    /* create, write over several sectors, reopen and compare */
    for (unsigned i = 0; i < sizeof(buf); ++i) buf[i] = (unsigned char)(i * 7 + 3);
    assert(OPEN(1, "/r0/new.dat", 0x100 | 3) == 0);
    assert(WRITE(1, buf, 4000) == 4000);       /* jobs carry at most 4096 bytes */
    assert(WRITE(1, buf + 4000, 2000) == 2000);
    assert(CLOSE(1) == 0);
    assert(OPEN(1, "/r0/new.dat", 0x100 | Q9A_MODE_EXCL | 3) == -(int)Q9_ERR_CEF);
    assert(OPEN(1, "/r0/NEW.DAT", 1) == 0);
    assert(stat_value(1, Q9A_SS_SIZE) == 6000);
    assert(READ(1, back, 4096) == 4096 && READ(1, back + 4096, 4096) == 1904 && !memcmp(back, buf, 6000));
    assert(SEEK(1, 4090) == 0 && READ(1, back, 20) == 20 && !memcmp(back, buf + 4090, 20));
    unsigned char fd[256];
    assert(job(Q9R_DESCRIPTOR, 1, 0, 0, 0, 0, fd, sizeof(fd), 0) == 0);
    if (os9000)     /* disk layout: sync word, size u32 LE at 20 */
        assert(fd[0] == 0xfd && fd[1] == 0xb0 && fd[20] == 0x70 && fd[21] == 0x17 && !fd[22] && !fd[23]);
    else
        assert(!(fd[0] & 0x80) && fd[9] == 0 && fd[10] == 0 && fd[11] == 0x17 && fd[12] == 0x70);
    assert(CLOSE(1) == 0);

    /* modification time of files and directories, and classic permissions */
    struct q9a_file_time when = {2028, 2, 29, 12, 34, 56, 0}, bad = {2028, 13, 1, 0, 0, 0, 0};
    assert(OPEN(1, "/r0/new.dat", 1) == 0);
    assert(job(Q9R_SETSTAT, 1, 0, 0, Q9A_SS_FILE_TIME, 0, &when, sizeof(when), 0) == 0);
    assert(job(Q9R_SETSTAT, 1, 0, 0, Q9A_SS_FILE_TIME, 0, &bad, sizeof(bad), 0) < 0);
    assert(job(Q9R_SETSTAT, 1, 0, 0, Q9A_SS_FILE_TIME, 0, &when, 4, 0) < 0);
    memset(fd, 0, sizeof(fd));
    assert(job(Q9R_DESCRIPTOR, 1, 0, 0, 0, 0, fd, sizeof(fd), 0) == 0);
    if (os9000) {
        uint32_t seconds = 1835440496U, found = 0;              /* 2028-02-29 12:34:56 */
        for (unsigned i = 0; i + 4 <= 64; i += 4) {
            uint32_t v = fd[i] | (uint32_t)fd[i + 1] << 8 | (uint32_t)fd[i + 2] << 16 | (uint32_t)fd[i + 3] << 24;
            if (v == seconds || v == seconds - 315532800U) ++found;
        }
        assert(found == 1);
        assert(job(Q9R_SETSTAT, 1, 0, 0, Q9A_SS_ATTR, 0x101, 0, 0, 0) == -(int)Q9_ERR_UNKSVC);
    } else {
        static const unsigned char date[5] = {128, 2, 29, 12, 34};
        assert(!memcmp(fd + 3, date, sizeof(date)));
        unsigned char before = fd[0];
        assert(job(Q9R_SETSTAT, 1, 0, 0, Q9A_SS_ATTR, 0x101, 0, 0, 0) == 0);
        assert(job(Q9R_DESCRIPTOR, 1, 0, 0, 0, 0, fd, sizeof(fd), 0) == 0 && fd[0] == 0x09);
        assert(job(Q9R_SETSTAT, 1, 0, 0, Q9A_SS_ATTR, (unsigned)((before & 0x38) << 5 | (before & 7)), 0, 0, 0) == 0);
        assert(job(Q9R_DESCRIPTOR, 1, 0, 0, 0, 0, fd, sizeof(fd), 0) == 0 && fd[0] == before);
    }
    assert(CLOSE(1) == 0);

    /* append and truncate on create */
    assert(OPEN(1, "/r0/new.dat", 0x100 | Q9A_MODE_APPEND | 3) == 0);
    assert(WRITE(1, "END", 3) == 3 && CLOSE(1) == 0);
    assert(OPEN(1, "/r0/new.dat", 1) == 0 && stat_value(1, Q9A_SS_SIZE) == 6003 && CLOSE(1) == 0);

    /* directories: create, fill, refuse removing a non-empty one, then remove */
    assert(job(Q9R_MKDIR, 0, "/r0/newdir", 0, 0, 0, 0, 0, 0) == 0);
    assert(job(Q9R_MKDIR, 0, "/r0/newdir", 0, 0, 0, 0, 0, 0) == -(int)Q9_ERR_CEF);
    assert(OPEN(2, "/r0/newdir/inner.txt", 0x100 | 3) == 0 && WRITE(2, "inner", 5) == 5 && CLOSE(2) == 0);
    assert(dir_has("/r0/newdir", "inner.txt", os9000));
    assert(job(Q9R_REMOVE, 0, "/r0/newdir", Q9A_MODE_DIR, 0, 0, 0, 0, 0) == -(int)Q9_ERR_DNE);
    assert(job(Q9R_REMOVE, 0, "/r0/newdir/inner.txt", 0, 0, 0, 0, 0, 0) == 0);
    assert(job(Q9R_REMOVE, 0, "/r0/newdir", Q9A_MODE_DIR, 0, 0, 0, 0, 0) == 0);
    assert(!dir_has("/r0", "newdir", os9000));
    assert(job(Q9R_REMOVE, 0, "/r0", Q9A_MODE_DIR, 0, 0, 0, 0, 0) == -(int)Q9_ERR_PERMIT);

    /* rename through the open parent directory */
    struct q9a_rename r = {"new.dat", "keep.dat"};
    assert(OPEN(3, "/r0", Q9A_MODE_DIR | 1) == 0);
    assert(job(Q9R_SETSTAT, 3, 0, 0, Q9A_SS_RENAME, 0, &r, sizeof(r), 0) == 0);
    assert(CLOSE(3) == 0);
    assert(dir_has("/r0", "keep.dat", os9000) && !dir_has("/r0", "new.dat", os9000));

    /* OS-9000 time stamps follow the clock: 0 while it is not set, creation time stays */
    if (os9000) {
        const uint32_t start = 1798830000U;     /* 2027-01-01 19:00:00 */
        uint32_t t[4], epoch;
        assert(OPEN(4, "/r0/stamp.txt", 0x100 | 3) == 0 && WRITE(4, "a", 1) == 1 && CLOSE(4) == 0);
        stamps("/r0/stamp.txt", 1, t);
        assert(!t[0] && !t[1] && !t[2] && !t[3]);
        assert(job(Q9R_REMOVE, 0, "/r0/stamp.txt", 0, 0, 0, 0, 0, 0) == 0);
        now = start;
        assert(OPEN(4, "/r0/stamp.txt", 0x100 | 3) == 0 && CLOSE(4) == 0);
        stamps("/r0/stamp.txt", 1, t);
        epoch = now - t[0];
        assert((epoch == 0 || epoch == 315532800U) && t[1] == t[0] && t[2] == t[0] && t[3] == t[0]);
        now = start + 90;
        assert(OPEN(4, "/r0/stamp.txt", 3) == 0 && WRITE(4, "ab", 2) == 2 && CLOSE(4) == 0);
        stamps("/r0/stamp.txt", 1, t);
        assert(t[0] == start - epoch && t[2] == now - epoch && t[3] == now - epoch);
        now = start + 200;
        assert(job(Q9R_REMOVE, 0, "/r0/stamp.txt", 0, 0, 0, 0, 0, 0) == 0);
        stamps("/r0", Q9A_MODE_DIR | 1, t);
        assert(t[2] == now - epoch);
    }

    /* a second, independent file: will be checked by the host reader */
    assert(OPEN(4, "/r0/small.txt", 0x100 | 3) == 0 && WRITE(4, "abcdefghij", 10) == 10 && CLOSE(4) == 0);

    /* free space */
    struct q9_volume_space space;
    assert(OPEN(0, "/r0", Q9A_MODE_DIR | 1) == 0);
    assert(job(Q9R_STATUS, 0, 0, 0, Q9A_SS_SPACE, 0, &space, sizeof(space), 0) == 0);
    assert(space.total_units && space.free_units && space.free_units < space.total_units);
    assert(CLOSE(0) == 0);

    /* raw partition: sector 0 is the identification block; size in sectors */
    assert(OPEN(6, "/r0@", 1) == 0);
    assert(stat_value(6, 0x26) == total);
    assert(READ(6, buf, 512) == 512 && !memcmp(buf, image + (size_t)first * 512, 512));
    assert(SEEK(6, 100) == 0 && READ(6, buf, 10) == 10 && !memcmp(buf, image + (size_t)first * 512 + 100, 10));
    assert(WRITE(6, buf, 10) == -(int)Q9_ERR_BMODE);
    assert(CLOSE(6) == 0);
    assert(OPEN(6, "/r0@", 3) == 0);
    assert(SEEK(6, 500) == 0 && WRITE(6, buf, 10) == 10);      /* rewrite the same bytes */
    assert(CLOSE(6) == 0);

    f = fopen(argv[1], "wb");
    assert(f && fwrite(image, 1, length, f) == length);
    fclose(f);
    printf("native rbf manager (%s): OK\n", argv[2]);
    return 0;
}
