/* Test a file on external media. The source is always opened read-only.
 * The fake driver redirects writes to an in-memory overlay. */
#define main manager_read_test_main
#include "manager_read_test.c"
#undef main
#include <stdlib.h>

static struct {
    uint32_t lbn;
    uint8_t bytes[512];
} changed[64];
static size_t used;
static long base;

static uint32_t overlay_read(void *g, Q9_DevList *dev, uint32_t lbn, uint8_t *buf)
{
    size_t i;
    (void)g; (void)dev;
    for (i = 0; i < used; ++i) {
        if (changed[i].lbn == lbn) {
            memcpy(buf, changed[i].bytes, 512);
            return Q9_ERR_OK;
        }
    }
    if (fseek(disk, base + (long)lbn * 512L, SEEK_SET) || fread(buf, 1, 512, disk) != 512)
        return Q9_ERR_PARAM;
    return Q9_ERR_OK;
}

static uint32_t overlay_write(void *g, Q9_DevList *dev, uint32_t lbn, const uint8_t *buf)
{
    size_t i;
    (void)g; (void)dev;
    for (i = 0; i < used && changed[i].lbn != lbn; ++i) {}
    assert(i < sizeof(changed) / sizeof(changed[0]));
    if (i == used) ++used;
    changed[i].lbn = lbn;
    memcpy(changed[i].bytes, buf, 512);
    return Q9_ERR_OK;
}

int main(int argc, char **argv)
{
    Q9_RbfDrvDispatch driver = {Q9_RBFDRV_MAGIC, 0, 0, overlay_read, overlay_write};
    Q9_DevList dev = {0};
    Q9RBFX_PathDesc pd = {0};
    uint8_t data[4096], expected[4096], patch[32];
    uint32_t got, pos, n;
    FILE *reference;
    assert(argc == 5);
    disk = fopen(argv[1], "rb"); assert(disk);
    base = strtol(argv[2], NULL, 0);
    reference = fopen(argv[4], "rb"); assert(reference);
    dev.drv_static = &driver;
    pd.com.dev = &dev;
    pd.com.mode = MODE_READ | MODE_WRITE;
    pd.com.name = (uint8_t *)argv[3];
    assert(rbf_open(&pd, 0) == Q9_ERR_OK && pd.disk_format && !pd.is_dir);
    for (pos = 0; pos < pd.file_size; pos += n) {
        n = pd.file_size - pos;
        if (n > sizeof(data)) n = sizeof(data);
        assert(fread(expected, 1, n, reference) == n);
        assert(os9k_read_at(&pd, pd.fd_lsn, pos, data, n, &got) == Q9_ERR_OK);
        assert(got == n && !memcmp(data, expected, n));
    }
    assert(fgetc(reference) == EOF && !used && pd.file_size >= 544);
    rewind(reference);
    assert(fread(expected, 1, 544, reference) == 544);
    for (n = 0; n < sizeof(patch); ++n) patch[n] = expected[500 + n] ^ 0xa5;
    assert(os9k_write_at(&pd, pd.fd_lsn, 500, patch, sizeof(patch), &got) == Q9_ERR_OK);
    assert(got == sizeof(patch) && used == 2);
    memcpy(expected + 500, patch, sizeof(patch));
    assert(rbf_open(&pd, 0) == Q9_ERR_OK);
    assert(os9k_read_at(&pd, pd.fd_lsn, 0, data, 544, &got) == Q9_ERR_OK);
    assert(got == 544 && !memcmp(data, expected, 544));
    printf("%s: %u bytes verified, cross-block overlay write and reopen OK\n", argv[3], pd.file_size);
    fclose(reference);
    fclose(disk);
    return 0;
}
