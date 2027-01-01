/* A QEMU-only consumer for the unlock protocol's synthetic test key. */
#include "q9bluetooth.h"
#include "q9rt.h"

int32_t q9_main_native(const char *args, uint32_t length)
{
    (void)args;
    (void)length;
    int path = q9_open(Q9_BT_DEVICE, Q9_UPDATE);
    if (path < 0) return -path;
    uint8_t key[Q9_BT_VAULT_KEY_SIZE];
    int count = q9_read(path, key, sizeof(key));
    unsigned matched = count == sizeof(key);
    volatile uint8_t *wipe = key;
    if (matched) {
        for (unsigned i = 0; i < sizeof(key); ++i) matched &= key[i] == (uint8_t)(i ^ 0x5a);
    }
    for (unsigned i = 0; i < sizeof(key); ++i) wipe[i] = 0;
    int second = q9_read(path, key, sizeof(key));
    for (unsigned i = 0; i < sizeof(key); ++i) wipe[i] = 0;
    if (q9_close(path) || !matched || second != -Q9_ERR_NOTRDY) return Q9_ERR_BMID;
    q9_putln(1, "PASS vault key consumed once");
    return 0;
}
