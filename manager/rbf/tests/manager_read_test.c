/* Exercise the actual manager with a file-backed fake block driver. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../rbf_common/q9rbf.c"

static FILE *disk;
static unsigned int writes;
static unsigned int fail_write_at;
static unsigned int fail_write_after_at;
static unsigned int fail_write_torn_at;
static unsigned int fail_read_at;
static unsigned int reads;
static int fail_read_after_write_failure;
static uint8_t inline_fd[512];
static uint32_t inline_lsn;
uint32_t q9rbfx_drv_initcall(void *entry, void *globals) { (void)entry; (void)globals; return 0; }
static uint32_t test_now = 1765500000U;      /* Q$Time of the fake kernel, 0: no time */
uint32_t q9rbfx_kcall(void *block)
{
    uint8_t *b = (uint8_t *)block;
    if (q9_getle16(b, Q9_PB_CODE) != Q9_SVC_TIME) return Q9_ERR_UNKSVC;
    q9_putle32(b, Q9X_TIME_SECONDS, test_now);
    return Q9_ERR_OK;
}
static uint32_t disk_read(void *g, Q9_DevList *dev, uint32_t lsn, uint8_t *buf)
{
    (void)g; (void)dev;
    ++reads;
    if (fail_read_at && reads == fail_read_at) return Q9_ERR_PARAM;
    if (inline_lsn && lsn == inline_lsn) { memcpy(buf, inline_fd, 512); return Q9_ERR_OK; }
    if (fseek(disk, (long)lsn * 512L, SEEK_SET) || fread(buf, 1, 512, disk) != 512) return Q9_ERR_PARAM;
    return Q9_ERR_OK;
}
static uint32_t disk_write(void *g, Q9_DevList *dev, uint32_t lsn, const uint8_t *buf)
{
    (void)g; (void)dev; ++writes;
    if (fail_write_at && writes == fail_write_at) {
        if (fail_read_after_write_failure) fail_read_at = reads + 1U;
        return Q9_ERR_PARAM;
    }
    if (fail_write_torn_at && writes == fail_write_torn_at) {
        if (fseek(disk, (long)lsn * 512L, SEEK_SET) || fwrite(buf, 1, 8, disk) != 8 || fflush(disk)) return Q9_ERR_PARAM;
        return Q9_ERR_PARAM;
    }
    if (fseek(disk, (long)lsn * 512L, SEEK_SET) || fwrite(buf, 1, 512, disk) != 512 || fflush(disk)) return Q9_ERR_PARAM;
    if (fail_write_after_at && writes == fail_write_after_at) return Q9_ERR_PARAM;
    return Q9_ERR_OK;
}
int main(int argc, char **argv)
{
    Q9_RbfDrvDispatch driver = {Q9_RBFDRV_MAGIC, 0, 0, disk_read, disk_write};
    Q9_DevList dev = {0};
    Q9RBFX_PathDesc pd = {0};
    uint8_t data[32];
    uint32_t got;
    int os9000;
    assert(argc == 3);
    os9000 = strcmp(argv[2], "os9000") == 0;
    disk = fopen(argv[1], "rb"); assert(disk);
    dev.drv_static = &driver;
    pd.com.dev = &dev; pd.com.mode = MODE_READ; pd.com.name = (uint8_t *)"/dd/sub/test.txt";
    assert(rbf_open(&pd, 0) == Q9_ERR_OK);
    assert(pd.disk_format == os9000 && pd.file_size == 13 && !pd.is_dir);
    if (!os9000) {
        uint8_t fd[512], sector[512];
        uint32_t lsn;
        assert(sec_read(&dev, pd.fd_lsn, fd) == Q9_ERR_OK);
        assert(fd_map_sector(fd, 0, &lsn) == Q9_ERR_OK);
        assert(sec_read(&dev, lsn, sector) == Q9_ERR_OK);
        assert(memcmp(sector, "Hallo OS9000\n", 13) == 0);
        fclose(disk); puts("classic manager read: OK"); return 0;
    }
    assert(os9k_read_at(&pd, pd.fd_lsn, 0, data, sizeof(data), &got) == Q9_ERR_OK);
    assert(got == 13 && memcmp(data, "Hallo OS9000\n", 13) == 0);
    assert(os9k_read_at(&pd, pd.fd_lsn, 6, data, 3, &got) == Q9_ERR_OK);
    assert(got == 3 && memcmp(data, "OS9", 3) == 0);
    assert(disk_read(0, &dev, pd.fd_lsn, inline_fd) == Q9_ERR_OK);
    inline_lsn = pd.fd_lsn;
    q9_putle32(inline_fd, 8, q9_getle32(inline_fd, 8) | 0x10000U);
    memcpy(inline_fd + 48, "Hallo OS9000\n", 13);
    q9_putle32(inline_fd, 4, 0);
    {
        uint32_t parity = 0xffffffffU, off;
        for (off = 0; off < 512; off += 4) parity ^= q9_getle32(inline_fd, off);
        q9_putle32(inline_fd, 4, parity);
    }
    assert(os9k_read_at(&pd, pd.fd_lsn, 3, data, 6, &got) == Q9_ERR_OK);
    assert(got == 6 && memcmp(data, "lo OS9", 6) == 0);
    inline_lsn = 0;
    pd.com.name = (uint8_t *)"/dd/sub/large";
    assert(rbf_open(&pd, 0) == Q9_ERR_OK && pd.file_size == 1024);
    assert(os9k_read_at(&pd, pd.fd_lsn, 500, data, sizeof(data), &got) == Q9_ERR_OK);
    assert(got == sizeof(data));
    for (got = 0; got < sizeof(data); ++got) assert(data[got] == (uint8_t)(500U + got));
    {
        uint8_t size[4] = {0, 0, 0, 0};
        pd.com.mode = MODE_READ;                    /* SS_Size needs a path opened for writing */
        assert(os9k_setstat(&pd, SS_SIZE, size) == Q9_ERR_BMODE);
        pd.com.mode = MODE_WRITE;
        assert(os9k_setstat(&pd, 0x7777U, size) == Q9_ERR_UNKSVC);
        assert(os9k_setstat(&pd, SS_SIZE, 0) == Q9_ERR_PARAM);
    }
    assert(writes == 0);
    fclose(disk); puts("OS-9000 manager read: OK"); return 0;
}
