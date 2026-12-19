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
            assert(os9k_bitmap_block(pd, index, &lsn) == Q9_ERR_OK);
            assert(sec_read(pd->com.dev, lsn, map) == Q9_ERR_OK);
        }
        if (!(map[(block % 4096U) / 8U] & (0x80U >> (block & 7U)))) ++count;
    }
    uint8_t space[12];
    assert(rbf_space(pd, space) == Q9_ERR_OK);
    assert(q9_getle32(space, 4) == count);
    return count;
}

static uint32_t links_of(Q9RBFX_PathDesc *pd, uint32_t lsn)
{
    uint8_t fd[512];
    assert(sec_read(pd->com.dev, lsn, fd) == Q9_ERR_OK);
    return q9_rbf_u16(os9k_format(pd), fd + 18U);
}

static void make(Q9RBFX_PathDesc *pd, const char *name, int dir, uint32_t expect)
{
    pd->com.name = (uint8_t *)name;
    assert(rbf_create(pd, dir) == expect);
}

#define FRAG_ROUNDS 80U                 /* more segments than one descriptor holds (57) */

static uint8_t frag_byte(uint32_t i) { return (uint8_t)(i * 13U + 5U); }

/* Grow name and a filler file block by block in turn, so that every block of name becomes its
 * own segment and the descriptor chain must grow. Returns the FD of name. */
static uint32_t write_fragmented(Q9RBFX_PathDesc *pd, const char *name, const char *filler)
{
    static uint8_t data[FRAG_ROUNDS * 512U];
    uint8_t fd[512];
    uint32_t i, actual, file, fill, ext;
    for (i = 0; i < sizeof(data); ++i) data[i] = frag_byte(i);
    make(pd, name, 0, Q9_ERR_OK);
    file = pd->fd_lsn;
    make(pd, filler, 0, Q9_ERR_OK);
    fill = pd->fd_lsn;
    for (i = 0; i < FRAG_ROUNDS; ++i) {
        assert(os9k_write_at(pd, file, i * 512U, data + i * 512U, 512U, &actual) == Q9_ERR_OK);
        assert(actual == 512U);
        assert(os9k_write_at(pd, fill, i * 512U, data, 512U, &actual) == Q9_ERR_OK);
    }
    assert(sec_read(pd->com.dev, file, fd) == Q9_ERR_OK);
    ext = q9_rbf_u32(os9k_format(pd), fd + OS9K_LINK_NEXT);
    assert(ext != file && q9_rbf_u32(os9k_format(pd), fd + OS9K_LINK_PREV) == ext);   /* two descriptors */
    assert(sec_read(pd->com.dev, ext, fd) == Q9_ERR_OK && q9_rbf_u32(os9k_format(pd), fd + 0U) == 0xfdb0b0fdU);
    assert(q9_rbf_u32(os9k_format(pd), fd + OS9K_LINK_PREV) == file && q9_rbf_u32(os9k_format(pd), fd + OS9K_LINK_NEXT) == file);
    {
        uint32_t parity = 0xffffffffU, off;
        for (off = 0U; off < 512U; off += 4U) parity ^= q9_rbf_u32(os9k_format(pd), fd + off);
        assert(parity == 0U);                           /* valid continuation descriptor */
    }
    return file;
}

static void check_fragmented(Q9RBFX_PathDesc *pd, uint32_t file, uint32_t patch_at)
{
    static uint8_t back[FRAG_ROUNDS * 512U];
    uint32_t i, got;
    assert(os9k_read_at(pd, file, 0, back, sizeof(back), &got) == Q9_ERR_OK && got == sizeof(back));
    for (i = 0; i < sizeof(back); ++i)
        assert(back[i] == (i >= patch_at && i < patch_at + 700U ? 0xA5U : frag_byte(i)));
}

static uint32_t write_file(Q9RBFX_PathDesc *pd, const char *name, const uint8_t *data, uint32_t n)
{
    uint32_t actual, step, done = 0U;
    make(pd, name, 0, Q9_ERR_OK);
    while (done < n) {                         /* uneven pieces: inline, expansion, block edges */
        step = n - done < 37U ? n - done : 37U + done % 300U;
        if (step > n - done) step = n - done;
        assert(os9k_write_at(pd, pd->fd_lsn, done, data + done, step, &actual) == Q9_ERR_OK);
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
    assert(rbf_open(pd, 0) == Q9_ERR_OK && pd->file_size == n && !pd->is_dir);
    assert(os9k_read_at(pd, pd->fd_lsn, 0, back, n, &got) == Q9_ERR_OK && got == n);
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
    int big_endian = argc == 3 && !strcmp(argv[2], "be");
    assert(argc == 2 || big_endian);
    disk = fopen(argv[1], "rb+"); assert(disk);
    dev.drv_static = &driver;
    pd.com.dev = &dev;
    pd.com.mode = MODE_READ | MODE_WRITE;
    assert(vol_info(&dev, &pd.dd_tot, &pd.dd_map, &pd.dd_dir, &pd.disk_format, &pd.dd_cluster) == Q9_ERR_OK);
    assert(pd.disk_format == (big_endian ? 5U : 1U));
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
        assert(sec_read(&dev, pd.fd_lsn, fd) == Q9_ERR_OK && (q9_rbf_u32(os9k_format(&pd), fd + 8U) & OS9K_FD_SMALL));
    }
    make(&pd, "/dd/big.dat", 0, Q9_ERR_CEF);
    make(&pd, "/dd/BIG.DAT", 0, Q9_ERR_CEF);              /* names are case-insensitive */

    /* directory: link counts, not-empty check, growth past the descriptor */
    make(&pd, "/dd/newdir", 1, Q9_ERR_OK);
    dir_lsn = pd.fd_lsn;
    assert(pd.is_dir && links_of(&pd, dir_lsn) == 2U && links_of(&pd, pd.dd_dir) == root_links + 1U);
    for (i = 0; i < 12; ++i) {                          /* 14 entries: more than fit inline */
        snprintf(name, sizeof(name), "/dd/newdir/entry_with_a_rather_long_name_%02u", i);
        make(&pd, name, 0, Q9_ERR_OK);
    }
    inner = write_file(&pd, "/dd/newdir/inner.dat", big, 1500);
    (void)inner;
    check_file(&pd, "/dd/newdir/inner.dat", big, 1500);
    check_file(&pd, "/dd/newdir/entry_with_a_rather_long_name_11", big, 0);
    pd.com.name = (uint8_t *)"/dd/newdir";
    assert(rbf_delete(&pd) == Q9_ERR_DNE);
    for (i = 0; i < 12; ++i) {
        snprintf(name, sizeof(name), "/dd/newdir/entry_with_a_rather_long_name_%02u", i);
        pd.com.name = (uint8_t *)name;
        assert(rbf_delete(&pd) == Q9_ERR_OK);
    }
    pd.com.name = (uint8_t *)"/dd/newdir/inner.dat";
    assert(rbf_delete(&pd) == Q9_ERR_OK);
    assert(rbf_delete(&pd) == Q9_ERR_PNNF);
    pd.com.name = (uint8_t *)"/dd/newdir";
    assert(rbf_delete(&pd) == Q9_ERR_OK);
    assert(links_of(&pd, pd.dd_dir) == root_links);

    /* SS_Size: truncate (as fopen "wb" does on an existing file), rewrite shorter, grow with zeros */
    {
        static uint8_t expect[5000];
        uint8_t size[4];
        uint32_t actual;
        check_file(&pd, "/dd/big.dat", big, sizeof(big));
        q9_putle32(size, 0U, 0U);
        assert(os9k_setstat(&pd, SS_SIZE, size) == Q9_ERR_OK && pd.file_size == 0U);
        check_file(&pd, "/dd/big.dat", big, 0);
        assert(os9k_write_at(&pd, pd.fd_lsn, 0, big + 7, 1200, &actual) == Q9_ERR_OK && actual == 1200U);
        memcpy(expect, big + 7, 1200);
        memset(expect + 1200, 0, sizeof(expect) - 1200);  /* old bytes behind the end must not return */
        q9_putle32(size, 0U, 1300U);
        assert(os9k_setstat(&pd, SS_SIZE, size) == Q9_ERR_OK && pd.file_size == 1300U);
        check_file(&pd, "/dd/big.dat", expect, 1300);
        q9_putle32(size, 0U, 5000U);
        assert(os9k_setstat(&pd, SS_SIZE, size) == Q9_ERR_OK);
        check_file(&pd, "/dd/big.dat", expect, 5000);
        assert(os9k_write_at(&pd, pd.fd_lsn, 0, big, sizeof(big), &actual) == Q9_ERR_OK);
        check_file(&pd, "/dd/big.dat", big, sizeof(big));

        check_file(&pd, "/dd/small.txt", small, sizeof(small));   /* inline file */
        q9_putle32(size, 0U, 4U);
        assert(os9k_setstat(&pd, SS_SIZE, size) == Q9_ERR_OK);
        q9_putle32(size, 0U, 8U);
        assert(os9k_setstat(&pd, SS_SIZE, size) == Q9_ERR_OK);
        check_file(&pd, "/dd/small.txt", (const uint8_t *)"abcd\0\0\0\0", 8);
        assert(os9k_write_at(&pd, pd.fd_lsn, 0, small, sizeof(small), &actual) == Q9_ERR_OK);
        check_file(&pd, "/dd/small.txt", small, sizeof(small));

        pd.com.name = (uint8_t *)"/dd";
        assert(rbf_open(&pd, 1) == Q9_ERR_OK && pd.is_dir);
        q9_putle32(size, 0U, 0U);
        assert(os9k_setstat(&pd, SS_SIZE, size) == Q9_ERR_PARAM);    /* not on directories */
    }

    /* SS_Rename in the open root directory */
    {
        uint8_t names[128];
        memset(names, 0, sizeof(names));
        strcpy((char *)names, "small.txt"); strcpy((char *)names + 64, "Renamed_Small.txt");
        assert(os9k_setstat(&pd, SS_RENAME, names) == Q9_ERR_OK);
        check_file(&pd, "/dd/renamed_small.txt", small, sizeof(small));
        pd.com.name = (uint8_t *)"/dd/small.txt";
        assert(rbf_open(&pd, 0) == Q9_ERR_PNNF);
        pd.com.name = (uint8_t *)"/dd";
        assert(rbf_open(&pd, 1) == Q9_ERR_OK);
        memset(names, 0, sizeof(names));
        strcpy((char *)names, "renamed_small.txt"); strcpy((char *)names + 64, "big.dat");
        assert(os9k_setstat(&pd, SS_RENAME, names) == Q9_ERR_CEF);
        strcpy((char *)names + 64, "a/b");
        assert(os9k_setstat(&pd, SS_RENAME, names) == Q9_ERR_BPNAM);
        memset(names + 64, 0, 64); strcpy((char *)names + 64, "..");
        assert(os9k_setstat(&pd, SS_RENAME, names) == Q9_ERR_BPNAM);
        memset(names + 64, 0, 64); strcpy((char *)names + 64, "x");
        names[0] = 'q';                                           /* old name missing */
        assert(os9k_setstat(&pd, SS_RENAME, names) == Q9_ERR_PNNF);
        memset(names, 0, sizeof(names));
        strcpy((char *)names, "Renamed_Small.TXT"); strcpy((char *)names + 64, "small.txt");
        assert(os9k_setstat(&pd, SS_RENAME, names) == Q9_ERR_OK);
        pd.com.mode = MODE_READ;
        assert(os9k_setstat(&pd, SS_RENAME, names) == Q9_ERR_BMODE);
        pd.com.mode = MODE_READ | MODE_WRITE;
        check_file(&pd, "/dd/small.txt", small, sizeof(small));
    }

    /* delete and re-create: no block may be lost */
    pd.com.name = (uint8_t *)"/dd/small.txt";
    assert(rbf_delete(&pd) == Q9_ERR_OK);
    pd.com.name = (uint8_t *)"/dd/big.dat";
    assert(rbf_delete(&pd) == Q9_ERR_OK);
    assert(free_blocks(&pd) == before);

    /* owner and time stamps: create takes group/user of the opener and the current time; write,
     * SS_Size and directory changes set mtime/utime, ctime stays */
    {
        uint8_t fd[512], size[4];
        uint32_t file, actual, t0 = test_now;
        pd.com.owner.gu.group = 3U;
        pd.com.owner.gu.user = 42U;
        make(&pd, "/dd/stamped", 0, Q9_ERR_OK);
        file = pd.fd_lsn;
        assert(sec_read(&dev, file, fd) == Q9_ERR_OK);
        assert(fd[big_endian ? 45 : 44] == 1 && fd[big_endian ? 44 : 45] == 0);
        assert(q9_rbf_u16(os9k_format(&pd), fd + OS9K_FD_GROUP) == 3U && q9_rbf_u16(os9k_format(&pd), fd + OS9K_FD_OWNER) == 42U);
        assert(q9_rbf_u32(os9k_format(&pd), fd + OS9K_FD_CTIME) == t0 && q9_rbf_u32(os9k_format(&pd), fd + OS9K_FD_ATIME) == t0);
        assert(q9_rbf_u32(os9k_format(&pd), fd + OS9K_FD_MTIME) == t0 && q9_rbf_u32(os9k_format(&pd), fd + OS9K_FD_UTIME) == t0);
        assert(sec_read(&dev, pd.dd_dir, fd) == Q9_ERR_OK && q9_rbf_u32(os9k_format(&pd), fd + OS9K_FD_MTIME) == t0);
        test_now = t0 + 100U;                           /* write through the dispatcher entry */
        {
            uint8_t block[64];
            memset(block, 0, sizeof(block));
            q9_putle32(block, Q9_IO_WRITE_BUFFER, (uint32_t)(uintptr_t)small);
            q9_putle32(block, Q9_IO_WRITE_COUNT, sizeof(small));
            if ((uintptr_t)small <= 0xffffffffU) {      /* 32-bit pointer in the block */
                assert(rbf_write(block, &pd, 0) == Q9_ERR_OK);
                assert(q9_getle32(block, Q9_IO_WRITE_COUNT) == sizeof(small));
            } else {                                    /* 64-bit host: same path below it */
                assert(os9k_write_at(&pd, file, 0, small, sizeof(small), &actual) == Q9_ERR_OK);
                assert(os9k_touch(&pd, file) == Q9_ERR_OK);
            }
        }
        assert(sec_read(&dev, file, fd) == Q9_ERR_OK);
        assert(q9_rbf_u32(os9k_format(&pd), fd + OS9K_FD_CTIME) == t0 && q9_rbf_u32(os9k_format(&pd), fd + OS9K_FD_MTIME) == t0 + 100U);
        assert(q9_rbf_u32(os9k_format(&pd), fd + OS9K_FD_UTIME) == t0 + 100U && q9_rbf_u32(os9k_format(&pd), fd + 20U) == sizeof(small));
        test_now = t0 + 200U;
        q9_putle32(size, 0U, 3U);
        assert(os9k_setstat(&pd, SS_SIZE, size) == Q9_ERR_OK);
        assert(sec_read(&dev, file, fd) == Q9_ERR_OK && q9_rbf_u32(os9k_format(&pd), fd + OS9K_FD_MTIME) == t0 + 200U);
        test_now = t0 + 300U;
        pd.com.name = (uint8_t *)"/dd/stamped";
        assert(rbf_delete(&pd) == Q9_ERR_OK);
        assert(sec_read(&dev, pd.dd_dir, fd) == Q9_ERR_OK && q9_rbf_u32(os9k_format(&pd), fd + OS9K_FD_MTIME) == t0 + 300U);
        test_now = t0;                                  /* OS-9000 V1 volume: epoch 1980 */
        {
            uint8_t ident[512];
            assert(sec_read(&dev, 0U, ident) == Q9_ERR_OK);
            q9_rbf_put16(os9k_format(&pd), ident + Q9RBF_RID_FLAGS, 0U);
            assert(sec_write(&dev, 0U, ident) == Q9_ERR_OK);
            make(&pd, "/dd/epoch80", 0, Q9_ERR_OK);
            assert(pd.disk_format == (big_endian ? 6U : 2U));
            assert(sec_read(&dev, pd.fd_lsn, fd) == Q9_ERR_OK);
            assert(q9_rbf_u32(os9k_format(&pd), fd + OS9K_FD_CTIME) == t0 - OS9K_EPOCH_1980);
            assert(rbf_delete(&pd) == Q9_ERR_OK);
            q9_rbf_put16(os9k_format(&pd), ident + Q9RBF_RID_FLAGS, Q9RBF_RID_EPOCH70);
            assert(sec_write(&dev, 0U, ident) == Q9_ERR_OK);
            assert(vol_info(&dev, &pd.dd_tot, &pd.dd_map, &pd.dd_dir, &pd.disk_format, &pd.dd_cluster) == Q9_ERR_OK);
            assert(pd.disk_format == (big_endian ? 5U : 1U));
        }
        test_now = 0U;                                  /* no clock: stamps stay 0, no error */
        make(&pd, "/dd/unstamped", 0, Q9_ERR_OK);
        assert(sec_read(&dev, pd.fd_lsn, fd) == Q9_ERR_OK && q9_rbf_u32(os9k_format(&pd), fd + OS9K_FD_CTIME) == 0U);
        assert(rbf_delete(&pd) == Q9_ERR_OK);
        test_now = t0;
        pd.com.owner.value = 0U;
        (void)actual;
    }
    assert(free_blocks(&pd) == before);

    /* descriptor chains: grow past one FD, overwrite across blocks in the continuation FD and at
     * the end of the root FD, grow a chain further, delete everything again */
    {
        static uint8_t patch[700];
        uint32_t file, actual;
        memset(patch, 0xA5, sizeof(patch));
        file = write_fragmented(&pd, "/dd/frag", "/dd/filler");
        check_fragmented(&pd, file, 0xffffffffU);
        for (actual = 0; actual < sizeof(patch); ++actual) patch[actual] = frag_byte(actual);
        assert(os9k_write_at(&pd, file, 0, patch, sizeof(patch), &actual) == Q9_ERR_OK);
        memset(patch, 0xA5, sizeof(patch));
        assert(os9k_write_at(&pd, file, 70U * 512U + 100U, patch, sizeof(patch), &actual) == Q9_ERR_OK);
        check_fragmented(&pd, file, 70U * 512U + 100U);
        for (actual = 0; actual < sizeof(patch); ++actual) patch[actual] = frag_byte(70U * 512U + 100U + actual);
        assert(os9k_write_at(&pd, file, 70U * 512U + 100U, patch, sizeof(patch), &actual) == Q9_ERR_OK);
        check_fragmented(&pd, file, 0xffffffffU);
        memset(patch, 0xA5, sizeof(patch));
        assert(os9k_write_at(&pd, file, 56U * 512U + 300U, patch, sizeof(patch), &actual) == Q9_ERR_OK);
        check_fragmented(&pd, file, 56U * 512U + 300U);
        pd.com.name = (uint8_t *)"/dd/frag";
        assert(rbf_open(&pd, 0) == Q9_ERR_OK && pd.file_size == FRAG_ROUNDS * 512U);
        q9_putle32(patch, 0U, FRAG_ROUNDS * 512U + 3000U);  /* SS_Size growth on a chain */
        assert(os9k_setstat(&pd, SS_SIZE, patch) == Q9_ERR_OK && pd.file_size == FRAG_ROUNDS * 512U + 3000U);
        pd.com.name = (uint8_t *)"/dd/frag";
        /* Corrupt a continuation first with bad parity, then a wrong back link
         * with valid parity. Neither may trigger a directory or bitmap write. */
        {
            uint8_t fd[512], bad[512];
            uint32_t ext, lbn, prior;
            assert(sec_read(&dev, file, fd) == Q9_ERR_OK);
            ext = q9_rbf_u32(os9k_format(&pd), fd + OS9K_LINK_NEXT);
            assert(ext != file && sec_read(&dev, ext, fd) == Q9_ERR_OK);
            memcpy(bad, fd, sizeof(bad));
            bad[4] ^= 1;
            assert(sec_write(&dev, ext, bad) == Q9_ERR_OK);
            for (i = 0; i < 2; ++i) {
                if (i) {
                    q9_rbf_put32(os9k_format(&pd), bad + OS9K_LINK_PREV, ext);
                    assert(os9k_store_fd(&pd, ext, bad) == Q9_ERR_OK);
                }
                prior = writes;
                assert(os9k_map_block(&pd, file, 70, &lbn) == Q9_ERR_PARAM);
                assert(os9k_read_at(&pd, file, 70 * 512, patch, 1, &actual) == Q9_ERR_PARAM);
                assert(os9k_append_block(&pd, file, &lbn) == Q9_ERR_PARAM);
                assert(rbf_delete(&pd) == Q9_ERR_PARAM && writes == prior);
            }
            assert(sec_write(&dev, ext, fd) == Q9_ERR_OK);
        }
        assert(rbf_delete(&pd) == Q9_ERR_OK);
        pd.com.name = (uint8_t *)"/dd/filler";
        assert(rbf_delete(&pd) == Q9_ERR_OK);
        assert(free_blocks(&pd) == before);              /* continuation FDs freed as well */
    }

    /* failures while adding a continuation descriptor (append order: bitmap data block, data
     * block, bitmap descriptor, new descriptor, link_next of the full one) */
    {
        static const uint8_t block[512];
        uint8_t fd[512], old[512];
        uint32_t file, fill, i, actual, out, free_now;
        make(&pd, "/dd/full", 0, Q9_ERR_OK);
        file = pd.fd_lsn;
        make(&pd, "/dd/full_filler", 0, Q9_ERR_OK);
        fill = pd.fd_lsn;
        for (i = 0; i < OS9K_SEGMENTS; ++i) {           /* exactly one full descriptor */
            assert(os9k_write_at(&pd, file, i * 512U, block, 512U, &actual) == Q9_ERR_OK);
            assert(os9k_write_at(&pd, fill, i * 512U, block, 512U, &actual) == Q9_ERR_OK);
        }
        assert(sec_read(&dev, file, old) == Q9_ERR_OK && q9_rbf_u32(os9k_format(&pd), old + OS9K_LINK_NEXT) == file);
        assert(q9_rbf_u32(os9k_format(&pd), old + 48U + (OS9K_SEGMENTS - 1U) * 8U + 4U) == 1U);
        free_now = free_blocks(&pd);
        fail_write_at = writes + 4U;                    /* new descriptor not written */
        assert(os9k_append_block(&pd, file, &out) == Q9_ERR_PARAM);
        fail_write_at = 0U;
        assert(free_blocks(&pd) == free_now);
        fail_write_at = writes + 5U;                    /* old descriptor unchanged: release */
        assert(os9k_append_block(&pd, file, &out) == Q9_ERR_PARAM);
        fail_write_at = 0U;
        assert(free_blocks(&pd) == free_now);
        assert(sec_read(&dev, file, fd) == Q9_ERR_OK && memcmp(fd, old, 512) == 0);
        fail_write_after_at = writes + 5U;              /* written, but reported as failed */
        assert(os9k_append_block(&pd, file, &out) == Q9_ERR_PARAM);
        fail_write_after_at = 0U;
        assert(free_blocks(&pd) == free_now - 2U);      /* now referenced: both stay */
        assert(sec_read(&dev, file, fd) == Q9_ERR_OK && q9_rbf_u32(os9k_format(&pd), fd + OS9K_LINK_NEXT) != file);
        assert(os9k_append_block(&pd, file, &out) == Q9_ERR_OK);   /* into the continuation FD */
        assert(free_blocks(&pd) == free_now - 3U);
        pd.com.name = (uint8_t *)"/dd/full";
        assert(rbf_delete(&pd) == Q9_ERR_OK);
        pd.com.name = (uint8_t *)"/dd/full_filler";
        assert(rbf_delete(&pd) == Q9_ERR_OK);
        assert(free_blocks(&pd) == before);             /* nothing lost */
    }

    /* leave files for the independent reader of the script */
    write_fragmented(&pd, "/dd/keep_frag.dat", "/dd/keep_filler");
    write_file(&pd, "/dd/keep_big.dat", big, sizeof(big));
    make(&pd, "/dd/keepdir", 1, Q9_ERR_OK);
    write_file(&pd, "/dd/keepdir/keep_small.txt", small, sizeof(small));
    fclose(disk);
    puts("OS-9000 manager create, write, read and delete: OK");
    return 0;
}
