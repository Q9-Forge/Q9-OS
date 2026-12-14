#include "../common/rbf_format.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static void fix_parity(uint8_t *p, size_t size)
{
    uint32_t parity = 0xffffffffU;
    size_t i;
    memset(p + 4, 0, 4);
    for (i = 0; i < size; i += 4)
        parity ^= (uint32_t)p[i] | ((uint32_t)p[i + 1] << 8) | ((uint32_t)p[i + 2] << 16) | ((uint32_t)p[i + 3] << 24);
    le32(p + 4, parity);
}
int main(void)
{
    uint8_t block[512] = {0};
    q9_rbf_volume vol;
    q9_rbf_fd fd;
    char name[45];
    uint32_t start, count;
    block[1] = 4; block[4] = 0; block[5] = 128; block[7] = 1; block[10] = 2;
    assert(q9_rbf_decode_volume(block, sizeof(block), 256, &vol) == 0);
    assert(vol.format == Q9_RBF_CLASSIC && vol.blocks == 1024 && vol.root_fd == 2);
    memset(block, 0, sizeof(block)); block[0] = 0x80; block[8] = 1; block[12] = 64;
    block[18] = 4; block[20] = 1;
    assert(q9_rbf_decode_fd(&vol, block, sizeof(block), &fd) == 0 && fd.directory && fd.size == 64);
    assert(q9_rbf_decode_segment(&vol, block, sizeof(block), 0, &start, &count) == 0 && start == 4 && count == 1);
    memset(block, 0, sizeof(block)); block[0] = 'a'; block[1] = 'b' | 0x80; block[31] = 4;
    assert(q9_rbf_decode_dirent(&vol, block, 32, name, sizeof(name), &start) == 0 && !strcmp(name, "ab") && start == 4);
    memset(block, 0, sizeof(block)); le32(block, 0xadb0b0adU); le32(block + 8, 1024);
    block[20] = 0; block[21] = 2; le32(block + 28, 1); le32(block + 40, 2); block[88] = 'L';
    assert(q9_rbf_decode_volume(block, sizeof(block), 0, &vol) == 0 && vol.format == Q9_RBF_OS9000_LE);
    memset(block, 0, sizeof(block)); le32(block, 0xfdb0b0fdU); le32(block + 8, 0x8000); block[18] = 3;
    le32(block + 20, 128); le32(block + 48, 4); le32(block + 52, 1); le32(block + 504, 2); le32(block + 508, 2); fix_parity(block, sizeof(block));
    assert(q9_rbf_decode_fd(&vol, block, sizeof(block), &fd) == 0 && fd.directory && fd.size == 128);
    assert(q9_rbf_decode_segment(&vol, block, sizeof(block), 0, &start, &count) == 0 && start == 4 && count == 1);
    block[100] ^= 1;
    assert(q9_rbf_decode_fd(&vol, block, sizeof(block), &fd) != 0);
    memset(block, 0, sizeof(block)); memcpy(block, "hello", 5); le32(block + 60, 2);
    assert(q9_rbf_decode_dirent(&vol, block, 64, name, sizeof(name), &start) == 0 && !strcmp(name, "hello") && start == 2);
    /* A complete 96-byte OS-9000 idblock has a byte-order tag at 88. */
    memset(block, 0, sizeof(block));
    le32(block, 0xadb0b0adU);
    block[8] = 2; block[20] = 2; block[31] = 1; block[40] = 1;
    block[88] = 'B';
    assert(q9_rbf_decode_volume(block, 95, 0, &vol) != 0);
    assert(q9_rbf_decode_volume(block, 96, 0, &vol) == 0);
    assert(vol.format == Q9_RBF_OS9000_BE && vol.blocks == 0x2000000U);
    assert(vol.root_fd == 0x1000000U && vol.bitmap_fd == 1 && vol.block_size == 512);
    block[88] = '?';
    assert(q9_rbf_decode_volume(block, sizeof(block), 0, &vol) != 0);
    puts("RBF format decoding: OK");
    return 0;
}
