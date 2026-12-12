/* Create, write, read and delete files and directories on an OS-9000 volume through the manager
 * functions (rbf_create, rbf_delete, os9k_write_at, os9k_read_at) with a file-backed fake block
 * driver. The script then checks the result with the independent host reader (rbf list/extract).
 * Usage: manager-fs-test <OS-9000 image, changed in place> */
#define main manager_read_test_main
#include "manager_read_test.c"
#undef main

static uint32_t free_blocks(Q9RBFX_PathDesc *pd)
{
    uint8_t map[512];
    uint32_t block, lsn = 0U, index = 0xffffffffU, count = 0U;
    for (block = 0U; block < pd->dd_tot; ++block) {
        if (block / 4096U != index) {
            index = block / 4096U;
            assert(os9k_bitmap_block(pd, index, &lsn) == ERR_OK);
            assert(sec_read(pd->com.dev, lsn, map) == ERR_OK);
        }
        if (!(map[(block % 4096U) / 8U] & (0x80U >> (block & 7U)))) ++count;
    }
    return count;
}

static uint32_t links_of(Q9RBFX_PathDesc *pd, uint32_t lsn)
{
    uint8_t fd[512];
    assert(sec_read(pd->com.dev, lsn, fd) == ERR_OK);
    return q9_getle16(fd, 18U);
}

static void make(Q9RBFX_PathDesc *pd, const char *name, int dir, uint32_t expect)
{
    pd->com.name = (uint8_t *)name;
    assert(rbf_create(pd, dir) == expect);
}

static uint32_t write_file(Q9RBFX_PathDesc *pd, const char *name, const uint8_t *data, uint32_t n)
{
    uint32_t actual, step, done = 0U;
    make(pd, name, 0, ERR_OK);
    while (done < n) {                         /* uneven pieces: inline, expansion, block edges */
        step = n - done < 37U ? n - done : 37U + done % 300U;
        if (step > n - done) step = n - done;
        assert(os9k_write_at(pd, pd->fd_lsn, done, data + done, step, &actual) == ERR_OK);
        assert(actual == step);
        done += step;
    }
    return pd->fd_lsn;
}

static void check_file(Q9RBFX_PathDesc *pd, const char *name, const uint8_t *data, uint32_t n)
{
    static uint8_t back[8192];
    uint32_t got;
    pd->com.name = (uint8_t *)name;
    pd->com.mode = MODE_READ;
    assert(rbf_open(pd, 0) == ERR_OK && pd->file_size == n && !pd->is_dir);
    assert(os9k_read_at(pd, pd->fd_lsn, 0, back, n, &got) == ERR_OK && got == n);
    assert(memcmp(back, data, n) == 0);
    pd->com.mode = MODE_READ | MODE_WRITE;
}

int main(int argc, char **argv)
{
    Q9_RbfDrvDispatch driver = {Q9_RBFDRV_MAGIC, 0, 0, disk_read, disk_write};
    Q9_DevList dev = {0};
    Q9RBFX_PathDesc pd = {0};
    static uint8_t big[5000], small[10];
    uint32_t i, before, root_links, dir_lsn, inner;
    char name[64];
    assert(argc == 2);
    disk = fopen(argv[1], "rb+"); assert(disk);
    dev.drv_static = &driver;
    pd.com.dev = &dev;
    pd.com.mode = MODE_READ | MODE_WRITE;
    assert(read_vol_info(&dev, &pd.dd_tot, &pd.dd_map, &pd.dd_dir, &pd.disk_format) == ERR_OK);
    assert(pd.disk_format == 1);
    before = free_blocks(&pd);
    root_links = links_of(&pd, pd.dd_dir);
    for (i = 0; i < sizeof(big); ++i) big[i] = (uint8_t)(i * 7U + 3U);
    for (i = 0; i < sizeof(small); ++i) small[i] = (uint8_t)('a' + i);

    /* file that grows from the descriptor into data blocks; small file stays inline */
    write_file(&pd, "/dd/big.dat", big, sizeof(big));
    check_file(&pd, "/dd/big.dat", big, sizeof(big));
    write_file(&pd, "/dd/small.txt", small, sizeof(small));
    check_file(&pd, "/dd/small.txt", small, sizeof(small));
    {
        uint8_t fd[512];
        assert(sec_read(&dev, pd.fd_lsn, fd) == ERR_OK && (q9_getle32(fd, 8U) & OS9K_FD_SMALL));
    }
    make(&pd, "/dd/big.dat", 0, ERR_CEF);
    make(&pd, "/dd/BIG.DAT", 0, ERR_CEF);              /* names are case-insensitive */

    /* directory: link counts, not-empty check, growth past the descriptor */
    make(&pd, "/dd/newdir", 1, ERR_OK);
    dir_lsn = pd.fd_lsn;
    assert(pd.is_dir && links_of(&pd, dir_lsn) == 2U && links_of(&pd, pd.dd_dir) == root_links + 1U);
    for (i = 0; i < 12; ++i) {                          /* 14 entries: more than fit inline */
        snprintf(name, sizeof(name), "/dd/newdir/entry_with_a_rather_long_name_%02u", i);
        make(&pd, name, 0, ERR_OK);
    }
    inner = write_file(&pd, "/dd/newdir/inner.dat", big, 1500);
    (void)inner;
    check_file(&pd, "/dd/newdir/inner.dat", big, 1500);
    check_file(&pd, "/dd/newdir/entry_with_a_rather_long_name_11", big, 0);
    pd.com.name = (uint8_t *)"/dd/newdir";
    assert(rbf_delete(&pd) == ERR_DNE);
    for (i = 0; i < 12; ++i) {
        snprintf(name, sizeof(name), "/dd/newdir/entry_with_a_rather_long_name_%02u", i);
        pd.com.name = (uint8_t *)name;
        assert(rbf_delete(&pd) == ERR_OK);
    }
    pd.com.name = (uint8_t *)"/dd/newdir/inner.dat";
    assert(rbf_delete(&pd) == ERR_OK);
    assert(rbf_delete(&pd) == ERR_PNNF);
    pd.com.name = (uint8_t *)"/dd/newdir";
    assert(rbf_delete(&pd) == ERR_OK);
    assert(links_of(&pd, pd.dd_dir) == root_links);

    /* delete and re-create: no block may be lost */
    pd.com.name = (uint8_t *)"/dd/small.txt";
    assert(rbf_delete(&pd) == ERR_OK);
    pd.com.name = (uint8_t *)"/dd/big.dat";
    assert(rbf_delete(&pd) == ERR_OK);
    assert(free_blocks(&pd) == before);

    /* leave files for the independent reader of the script */
    write_file(&pd, "/dd/keep_big.dat", big, sizeof(big));
    make(&pd, "/dd/keepdir", 1, ERR_OK);
    write_file(&pd, "/dd/keepdir/keep_small.txt", small, sizeof(small));
    fclose(disk);
    puts("OS-9000 manager create, write, read and delete: OK");
    return 0;
}
