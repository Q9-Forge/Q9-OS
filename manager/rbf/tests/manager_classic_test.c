/* Create, write, read and delete on a classic RBF volume through the manager functions
 * (rbf_create, classic_write, rbf_delete) with a file-backed fake block driver, for any cluster
 * size (DD_BIT). The script checks the result with the host tool (rbf extract, rbf check).
 * Usage: manager-classic-test <classic image with 512-byte sectors, changed in place> */
#define main manager_read_test_main
#include "manager_read_test.c"
#undef main

static uint8_t pattern(uint32_t i) { return (uint8_t)(i * 7U + 11U); }

/* Free clusters in the bitmap (bits below dd_tot / dd_cluster). */
static uint32_t free_clusters(Q9RBFX_PathDesc *pd)
{
    uint8_t map[512];
    uint32_t c, count = 0U, sector = 0xffffffffU, clusters = pd->dd_tot / pd->dd_cluster;
    for (c = 0U; c < clusters; ++c) {
        if (1U + c / 4096U != sector) {
            sector = 1U + c / 4096U;
            assert(sec_read(pd->com.dev, sector, map) == Q9_ERR_OK);
        }
        if (!(map[(c % 4096U) / 8U] & (0x80U >> (c & 7U)))) ++count;
    }
    uint8_t space[12];
    assert(rbf_space(pd, space) == Q9_ERR_OK);
    assert(q9_getle32(space, 4) == count);
    return count;
}

static void make(Q9RBFX_PathDesc *pd, const char *name, int dir, uint32_t expect)
{
    pd->com.name = (uint8_t *)name;
    assert(rbf_create(pd, dir) == expect);
}

/* Append n bytes of the pattern from offset 'from' to the open file of pd. */
static void append(Q9RBFX_PathDesc *pd, uint32_t from, uint32_t n)
{
    static uint8_t data[8192];
    uint32_t i, sent;
    assert(n <= sizeof(data));
    for (i = 0U; i < n; ++i) data[i] = pattern(from + i);
    pd->file_pos = from;
    assert(classic_write(pd, data, n, 0, &sent) == Q9_ERR_OK && sent == n);
}

/* Read a whole classic file through its segment list and compare it with the pattern. */
static void check_file(Q9RBFX_PathDesc *pd, const char *name, uint32_t size)
{
    uint8_t fd[512], sec[512];
    uint32_t pos, lsn, k;
    pd->com.name = (uint8_t *)name;
    assert(rbf_open(pd, 0) == Q9_ERR_OK && pd->file_size == size);
    assert(sec_read(pd->com.dev, pd->fd_lsn, fd) == Q9_ERR_OK);
    assert(pd->fd_lsn % pd->dd_cluster == 0U);               /* FD at a cluster start */
    for (k = 0U; k < Q9RBF_FD_MAX_SEGS; ++k) {                /* segments start at clusters */
        uint32_t off = Q9RBF_FD_SEG_OFF + k * Q9RBF_FD_SEG_SIZE;
        if (!be16(fd, off + 3U)) break;
        assert(be24(fd, off) % pd->dd_cluster == 0U);
    }
    for (pos = 0U; pos < size; pos += 512U) {
        assert(fd_map_sector(fd, pos / 512U, &lsn) == Q9_ERR_OK);
        assert(sec_read(pd->com.dev, lsn, sec) == Q9_ERR_OK);
        for (k = 0U; k < 512U && pos + k < size; ++k) assert(sec[k] == pattern(pos + k));
    }
    pd->com.mode = MODE_READ | MODE_WRITE;
}

static void delete(Q9RBFX_PathDesc *pd, const char *name)
{
    pd->com.name = (uint8_t *)name;
    assert(rbf_delete(pd) == Q9_ERR_OK);
}

int main(int argc, char **argv)
{
    Q9_RbfDrvDispatch driver = {Q9_RBFDRV_MAGIC, 0, 0, disk_read, disk_write};
    Q9_DevList dev = {0};
    Q9RBFX_PathDesc pd = {0}, other;
    uint32_t before, i, a_size = 0U, b_size = 0U;
    char name[64];
    assert(argc == 2);
    disk = fopen(argv[1], "rb+"); assert(disk);
    dev.drv_static = &driver;
    pd.com.dev = &dev;
    pd.com.mode = MODE_READ | MODE_WRITE;
    assert(vol_info(&dev, &pd.dd_tot, &pd.dd_map, &pd.dd_dir, &pd.disk_format,
                         &pd.dd_cluster) == Q9_ERR_OK);
    assert(pd.disk_format == 0U && pd.dd_cluster >= 1U);
    before = free_clusters(&pd);

    /* a file that grows in odd pieces across sector and cluster edges */
    make(&pd, "/dd/grow.dat", 0, Q9_ERR_OK);
    for (i = 0U; i < 7000U; i += 333U) append(&pd, i, i + 333U > 7000U ? 7000U - i : 333U);
    check_file(&pd, "/dd/grow.dat", 7000U);

    /* two files growing in turn: every new cluster is a new segment */
    make(&pd, "/dd/a.dat", 0, Q9_ERR_OK);
    other = pd;
    make(&other, "/dd/b.dat", 0, Q9_ERR_OK);
    for (i = 0U; i < 12U; ++i) {
        append(&pd, a_size, 700U); a_size += 700U;
        append(&other, b_size, 300U); b_size += 300U;
    }
    check_file(&pd, "/dd/a.dat", a_size);
    check_file(&pd, "/dd/b.dat", b_size);

    /* a directory with more entries than one sector holds (16) */
    make(&pd, "/dd/cdir", 1, Q9_ERR_OK);
    for (i = 0U; i < 40U; ++i) {
        snprintf(name, sizeof(name), "/dd/cdir/entry_%02u", i);
        make(&pd, name, 0, Q9_ERR_OK);
        append(&pd, 0U, i);
    }
    make(&pd, "/dd/cdir/entry_07", 0, Q9_ERR_CEF);
    for (i = 0U; i < 40U; ++i) {
        snprintf(name, sizeof(name), "/dd/cdir/entry_%02u", i);
        check_file(&pd, name, i);
    }

    /* delete everything: every cluster comes back */
    for (i = 0U; i < 40U; ++i) {
        snprintf(name, sizeof(name), "/dd/cdir/entry_%02u", i);
        delete(&pd, name);
    }
    delete(&pd, "/dd/cdir");
    delete(&pd, "/dd/a.dat");
    delete(&pd, "/dd/b.dat");
    delete(&pd, "/dd/grow.dat");
    assert(free_clusters(&pd) == before);

    /* leave files for the independent reader and rbf check */
    make(&pd, "/dd/keep_c.dat", 0, Q9_ERR_OK);
    append(&pd, 0U, 5000U);
    make(&pd, "/dd/keepdir", 1, Q9_ERR_OK);
    make(&pd, "/dd/keepdir/keep_small", 0, Q9_ERR_OK);
    append(&pd, 0U, 10U);
    fclose(disk);
    printf("classic manager write, cluster size %u: OK\n", (unsigned int)pd.dd_cluster);
    return 0;
}
