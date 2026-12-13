/* Exercise write primitives against a disposable file-backed image. */
#define main manager_read_test_main
#include "manager_read_test.c"
#undef main
#include "../rbf_common/q9rbf_os9000_write.h"

int main(int argc, char **argv)
{
    Q9_RbfDrvDispatch driver = {Q9_RBFDRV_MAGIC, 0, 0, disk_read, disk_write};
    Q9_DevList dev = {0};
    Q9RBFX_PathDesc pd = {0};
    q9_rbf_volume volume;
    q9_rbf_fd info;
    uint8_t original[512], bitmap[512], descriptor[512], payload[4096], output[4096];
    uint32_t first, second, lsn, count, actual, i, seed, length;
    assert(argc == 2);
    disk = fopen(argv[1], "rb+"); assert(disk);
    dev.drv_static = &driver; pd.com.dev = &dev;
    assert(vol_info(&dev, &pd.dd_tot, &pd.dd_map, &pd.dd_dir, &pd.disk_format, &pd.dd_cluster) == Q9_ERR_OK);
    assert(pd.disk_format == 1);
    assert(os9k_bitmap_block(&pd, 0, &lsn) == Q9_ERR_OK);
    assert(disk_read(0, &dev, lsn, original) == Q9_ERR_OK);
    fail_write_at = writes + 1U;
    assert(os9k_alloc(&pd, &first) == Q9_ERR_PARAM);
    fail_write_at = 0;
    assert(disk_read(0, &dev, lsn, bitmap) == Q9_ERR_OK && memcmp(original, bitmap, 512) == 0);
    fail_write_after_at = writes + 1U; /* bitmap reached disk before error */
    assert(os9k_alloc(&pd, &first) == Q9_ERR_PARAM);
    fail_write_after_at = 0;
    assert(disk_read(0, &dev, lsn, bitmap) == Q9_ERR_OK && memcmp(original, bitmap, 512) == 0);
    assert(os9k_alloc(&pd, &first) == Q9_ERR_OK);
    assert(os9k_alloc(&pd, &second) == Q9_ERR_OK && first != second);
    assert(os9k_bitmap_change(&pd, first, 1) == Q9_ERR_PARAM);
    assert(os9k_bitmap_change(&pd, second, 0) == Q9_ERR_OK);
    assert(os9k_bitmap_change(&pd, second, 0) == Q9_ERR_PARAM);
    assert(os9k_bitmap_change(&pd, first, 0) == Q9_ERR_OK);
    assert(disk_read(0, &dev, lsn, bitmap) == Q9_ERR_OK && memcmp(original, bitmap, 512) == 0);
    assert(os9k_bitmap_change(&pd, 0, 0) == Q9_ERR_PARAM);
    assert(os9k_bitmap_change(&pd, pd.dd_tot, 0) == Q9_ERR_PARAM);
    memset(bitmap, 0xff, sizeof(bitmap));
    assert(sec_write(&dev, lsn, bitmap) == Q9_ERR_OK);
    assert(os9k_alloc(&pd, &first) == Q9_ERR_OK && first == 4096U);
    assert(os9k_bitmap_change(&pd, first, 0) == Q9_ERR_OK);
    assert(sec_write(&dev, lsn, original) == Q9_ERR_OK);
    assert(sec_read(&dev, pd.dd_dir, descriptor) == Q9_ERR_OK);
    assert(os9k_store_fd(&pd, pd.dd_dir, descriptor) == Q9_ERR_OK);
    assert(sec_read(&dev, pd.dd_dir, descriptor) == Q9_ERR_OK);
    volume = os9k_volume(&pd);
    assert(q9_rbf_decode_fd(&volume, descriptor, sizeof(descriptor), &info) == 0 && info.directory);
    assert(os9k_alloc(&pd, &first) == Q9_ERR_OK);
    memset(descriptor, 0, sizeof(descriptor));
    q9_putle32(descriptor, 0, 0xfdb0b0fdU);
    q9_putle32(descriptor, 504, first);
    q9_putle32(descriptor, 508, first);
    assert(os9k_store_fd(&pd, first, descriptor) == Q9_ERR_OK);
    assert(os9k_bitmap_block(&pd, 0, &lsn) == Q9_ERR_OK);
    assert(sec_read(&dev, lsn, original) == Q9_ERR_OK);
    fail_write_at = writes + 2U; /* allocation succeeds; zeroing fails */
    assert(os9k_append_block(&pd, first, &second) == Q9_ERR_PARAM);
    fail_write_at = 0;
    assert(sec_read(&dev, lsn, bitmap) == Q9_ERR_OK && memcmp(original, bitmap, 512) == 0);
    assert(os9k_map_block(&pd, first, 0, &second) == Q9_ERR_EOF);
    /* A failed write that left the old descriptor intact releases the block. */
    assert(os9k_alloc(&pd, &second) == Q9_ERR_OK);
    assert(os9k_bitmap_change(&pd, second, 0) == Q9_ERR_OK);
    fail_write_at = writes + 3U; /* allocation, zero data, descriptor write */
    assert(os9k_append_block(&pd, first, &count) == Q9_ERR_PARAM);
    fail_write_at = 0;
    assert(os9k_map_block(&pd, first, 0, &count) == Q9_ERR_EOF);
    assert(sec_read(&dev, lsn, bitmap) == Q9_ERR_OK && memcmp(original, bitmap, 512) == 0);
    /* If the driver wrote the descriptor and then reported an error, the
     * referenced block must stay allocated. */
    fail_write_after_at = writes + 3U;
    assert(os9k_append_block(&pd, first, &count) == Q9_ERR_PARAM);
    fail_write_after_at = 0;
    assert(os9k_map_block(&pd, first, 0, &count) == Q9_ERR_OK && count == second);
    assert(os9k_bitmap_change(&pd, second, 1) == Q9_ERR_PARAM);
    /* Restore the test fixture: remove the reference before freeing. */
    assert(sec_read(&dev, first, descriptor) == Q9_ERR_OK);
    q9_putle32(descriptor, 48, 0); q9_putle32(descriptor, 52, 0);
    assert(os9k_store_fd(&pd, first, descriptor) == Q9_ERR_OK);
    assert(os9k_bitmap_change(&pd, second, 0) == Q9_ERR_OK);
    /* With unreadable metadata the block remains reserved: freeing it could
     * corrupt a descriptor that actually reached the device. */
    fail_write_at = writes + 3U;
    fail_read_after_write_failure = 1;
    assert(os9k_append_block(&pd, first, &count) == Q9_ERR_PARAM);
    fail_write_at = 0; fail_read_at = 0; fail_read_after_write_failure = 0;
    assert(os9k_map_block(&pd, first, 0, &count) == Q9_ERR_EOF);
    assert(os9k_bitmap_change(&pd, second, 1) == Q9_ERR_PARAM);
    assert(os9k_bitmap_change(&pd, second, 0) == Q9_ERR_OK);
    /* A torn descriptor must never cause the new block to be freed. */
    assert(sec_read(&dev, first, descriptor) == Q9_ERR_OK);
    fail_write_torn_at = writes + 3U;
    assert(os9k_append_block(&pd, first, &count) == Q9_ERR_PARAM);
    fail_write_torn_at = 0;
    assert(os9k_bitmap_change(&pd, second, 1) == Q9_ERR_PARAM);
    assert(os9k_store_fd(&pd, first, descriptor) == Q9_ERR_OK);
    assert(os9k_bitmap_change(&pd, second, 0) == Q9_ERR_OK);
    assert(os9k_append_block(&pd, first, &second) == Q9_ERR_OK);
    assert(os9k_map_block(&pd, first, 0, &lsn) == Q9_ERR_OK && lsn == second);
    for (i = 0; i < sizeof(payload); ++i) payload[i] = (uint8_t)i;
    assert(os9k_write_at(&pd, first, 0, payload, 800, &actual) == Q9_ERR_OK && actual == 800);
    assert(os9k_read_at(&pd, first, 0, output, sizeof(output), &actual) == Q9_ERR_OK && actual == 800);
    assert(memcmp(payload, output, 800) == 0);
    assert(os9k_write_at(&pd, first, 900, payload, 1, &actual) == Q9_ERR_PARAM);
    seed = 0x12345678U; length = 800;
    for (i = 0; i < 250; ++i) {
        uint8_t chunk[96];
        uint32_t off, n, j;
        seed = seed * 1664525U + 1013904223U;
        off = seed % (length + 1U);
        seed = seed * 1664525U + 1013904223U;
        n = 1U + seed % sizeof(chunk);
        if (n > sizeof(payload) - off) n = sizeof(payload) - off;
        for (j = 0; j < n; ++j) chunk[j] = (uint8_t)(i + j);
        assert(os9k_write_at(&pd, first, off, chunk, n, &actual) == Q9_ERR_OK && actual == n);
        memcpy(payload + off, chunk, n);
        if (off + n > length) length = off + n;
        assert(os9k_read_at(&pd, first, 0, output, sizeof(output), &actual) == Q9_ERR_OK && actual == length);
        assert(memcmp(payload, output, length) == 0);
    }
    assert(sec_read(&dev, first, descriptor) == Q9_ERR_OK);
    assert(q9_rbf_decode_fd(&volume, descriptor, sizeof(descriptor), &info) == 0);
    memcpy(inline_fd, descriptor, sizeof(inline_fd));
    inline_lsn = first;
    inline_fd[32] ^= 1U; /* parity failure must not write */
    count = writes;
    assert(os9k_write_at(&pd, first, 0, payload, 1, &actual) == Q9_ERR_PARAM);
    assert(writes == count);
    inline_lsn = 0;
    for (i = 0; i < (512U - 56U) / 8U; ++i) {
        uint32_t start, k;
        assert(q9_rbf_decode_segment(&volume, descriptor, sizeof(descriptor), i, &start, &count) == 0);
        if (!count) break;
        for (k = 0; k < count; ++k) assert(os9k_bitmap_change(&pd, start + k, 0) == Q9_ERR_OK);
    }
    assert(os9k_bitmap_change(&pd, first, 0) == Q9_ERR_OK);
    /* A small file stays inline until it grows beyond the FD payload. */
    assert(os9k_alloc(&pd, &first) == Q9_ERR_OK);
    memset(descriptor, 0, sizeof(descriptor));
    q9_putle32(descriptor, 0, 0xfdb0b0fdU);
    q9_putle32(descriptor, 8, 0x10000U);
    q9_putle32(descriptor, 504, first); q9_putle32(descriptor, 508, first);
    assert(os9k_store_fd(&pd, first, descriptor) == Q9_ERR_OK);
    assert(os9k_write_at(&pd, first, 0, payload, 300, &actual) == Q9_ERR_OK && actual == 300);
    assert(sec_read(&dev, first, descriptor) == Q9_ERR_OK);
    assert(q9_rbf_decode_fd(&volume, descriptor, sizeof(descriptor), &info) == 0 && info.inline_data);
    assert(os9k_read_at(&pd, first, 0, output, sizeof(output), &actual) == Q9_ERR_OK && actual == 300);
    assert(memcmp(payload, output, 300) == 0);
    assert(os9k_bitmap_block(&pd, 0, &lsn) == Q9_ERR_OK);
    assert(sec_read(&dev, lsn, original) == Q9_ERR_OK);
    fail_write_at = writes + 3U; /* allocation, copied data, descriptor */
    assert(os9k_write_at(&pd, first, 300, payload + 300, 300, &actual) == Q9_ERR_PARAM);
    fail_write_at = 0;
    assert(sec_read(&dev, lsn, bitmap) == Q9_ERR_OK && memcmp(original, bitmap, 512) == 0);
    assert(os9k_read_at(&pd, first, 0, output, sizeof(output), &actual) == Q9_ERR_OK && actual == 300);
    assert(memcmp(payload, output, 300) == 0);
    fail_write_after_at = writes + 3U;
    assert(os9k_write_at(&pd, first, 300, payload + 300, 300, &actual) == Q9_ERR_PARAM);
    fail_write_after_at = 0;
    assert(sec_read(&dev, first, descriptor) == Q9_ERR_OK);
    assert(q9_rbf_decode_fd(&volume, descriptor, sizeof(descriptor), &info) == 0 && !info.inline_data && info.size == 300);
    assert(os9k_read_at(&pd, first, 0, output, sizeof(output), &actual) == Q9_ERR_OK && actual == 300);
    assert(memcmp(payload, output, 300) == 0);
    assert(os9k_write_at(&pd, first, 300, payload + 300, 300, &actual) == Q9_ERR_OK && actual == 300);
    assert(sec_read(&dev, first, descriptor) == Q9_ERR_OK);
    assert(q9_rbf_decode_fd(&volume, descriptor, sizeof(descriptor), &info) == 0 && !info.inline_data && info.size == 600);
    assert(os9k_read_at(&pd, first, 0, output, sizeof(output), &actual) == Q9_ERR_OK && actual == 600);
    assert(memcmp(payload, output, 600) == 0);
    for (i = 0; i < (512U - 56U) / 8U; ++i) {
        uint32_t start, k;
        assert(q9_rbf_decode_segment(&volume, descriptor, sizeof(descriptor), i, &start, &count) == 0);
        if (!count) break;
        for (k = 0; k < count; ++k) assert(os9k_bitmap_change(&pd, start + k, 0) == Q9_ERR_OK);
    }
    assert(os9k_bitmap_change(&pd, first, 0) == Q9_ERR_OK);
    /* Directory insertion crosses a sector boundary and reuses a free slot. */
    assert(os9k_alloc(&pd, &first) == Q9_ERR_OK);
    memset(descriptor, 0, sizeof(descriptor));
    q9_putle32(descriptor, 0, 0xfdb0b0fdU);
    q9_putle32(descriptor, 504, first); q9_putle32(descriptor, 508, first);
    assert(os9k_store_fd(&pd, first, descriptor) == Q9_ERR_OK);
    assert(os9k_dir_insert(&pd, pd.dd_dir, "bad/name", 8, first) == Q9_ERR_BPNAM);
    assert(os9k_dir_insert(&pd, pd.dd_dir, "..", 2, first) == Q9_ERR_BPNAM);
    assert(os9k_dir_insert(&pd, pd.dd_dir, "01234567890123456789012345678901234567890123", 44, first) == Q9_ERR_BPNAM);
    fail_write_at = writes + 1U;
    assert(os9k_dir_insert(&pd, pd.dd_dir, "failed", 6, first) == Q9_ERR_PARAM);
    fail_write_at = 0;
    assert(os9k_dir_find(&pd, pd.dd_dir, "failed", 6, &second) == Q9_ERR_PNNF);
    assert(os9k_dir_insert(&pd, pd.dd_dir, "0123456789012345678901234567890123456789012", 43, first) == Q9_ERR_OK);
    assert(os9k_dir_find(&pd, pd.dd_dir, "0123456789012345678901234567890123456789012", 43, &second) == Q9_ERR_OK && first == second);
    assert(os9k_dir_insert(&pd, pd.dd_dir, "SUB", 3, first) == Q9_ERR_CEF);
    for (i = 0; i < 12; ++i) {
        char name[16];
        int n = snprintf(name, sizeof(name), "new%02u", i);
        assert(n > 0);
        assert(os9k_dir_insert(&pd, pd.dd_dir, name, (uint32_t)n, first) == Q9_ERR_OK);
        assert(os9k_dir_find(&pd, pd.dd_dir, name, (uint32_t)n, &second) == Q9_ERR_OK && first == second);
    }
    assert(sec_read(&dev, pd.dd_dir, descriptor) == Q9_ERR_OK);
    assert(q9_rbf_decode_fd(&volume, descriptor, sizeof(descriptor), &info) == 0 && info.size > 512);
    length = info.size;
    /* Root originally has dot, dot-dot and sub; clear the added long name. */
    memset(output, 0, 64);
    assert(os9k_write_at(&pd, pd.dd_dir, 3U * 64U, output, 64, &actual) == Q9_ERR_OK && actual == 64);
    assert(os9k_dir_insert(&pd, pd.dd_dir, "reused", 6, first) == Q9_ERR_OK);
    assert(os9k_dir_find(&pd, pd.dd_dir, "reused", 6, &second) == Q9_ERR_OK && first == second);
    assert(sec_read(&dev, pd.dd_dir, descriptor) == Q9_ERR_OK);
    assert(q9_rbf_decode_fd(&volume, descriptor, sizeof(descriptor), &info) == 0 && info.size == length);
    fclose(disk); puts("OS-9000 bitmap and descriptor writes: OK"); return 0;
}
