#include "bond_files.h"
#include "q9io_abi.h"
#include "q9rt.h"

static int read_slot(void *context, unsigned slot, uint8_t *bytes, size_t capacity)
{
    const struct q9_bt_bond_files *files = context;
    int fd = q9_open(files->slot[slot], Q9_READ);
    if (fd == -Q9_ERR_PNNF) return 0;
    if (fd < 0) return -1;
    uint32_t size;
    int result = -1;
    if (!q9_getstat(fd, Q9A_SS_SIZE, &size)) {
        if (!size || size > capacity) result = Q9_BT_BOND_DAMAGED;
        else if (q9_read(fd, bytes, size) == (int)size) result = (int)size;
    }
    return q9_close(fd) ? -1 : result;
}

static int write_slot(void *context, unsigned slot, const uint8_t *bytes, size_t length)
{
    const struct q9_bt_bond_files *files = context;
    int fd = q9_create(files->slot[slot], Q9_WRITE, 3);
    if (fd < 0) return -1;
    int length_written = q9_write(fd, bytes, length);
    return q9_close(fd) || length_written != (int)length ? -1 : 0;
}

static int remove_slot(void *context, unsigned slot)
{
    const struct q9_bt_bond_files *files = context;
    int result = q9_delete(files->slot[slot], Q9_WRITE);
    return result == -Q9_ERR_PNNF ? 0 : result;
}

void q9_bt_bond_files_io(struct q9_bt_bond_io *io, struct q9_bt_bond_files *files)
{
    *io = (struct q9_bt_bond_io){files, read_slot, write_slot, remove_slot};
}
