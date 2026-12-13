/* Keep devices initialized after the last path is closed. */
#include "q9rt.h"
#include "q9iosvc_x86.h"
#include "q9io_x86.h"

static unsigned request(unsigned code, unsigned arg, uint8_t *block)
{
    unsigned size = code == Q9_IO_ATTACH ? Q9_IO_ATTACH_SIZE : Q9_IO_DETACH_SIZE;
    memset(block, 0, size);
    q9_putle16(block, Q9_PB_CODE, code);
    q9_putle16(block, Q9_PB_EDITION, 1);
    q9_putle32(block, Q9_PB_PARAM_SIZE, size);
    if (code == Q9_IO_ATTACH) {
        q9_putle32(block, Q9_IO_ATTACH_NAME, arg);
        q9_putle16(block, Q9_IO_ATTACH_MODE, Q9_UPDATE);
    } else
        q9_putle32(block, Q9_IO_DETACH_DEV, arg);
    return q9rt_syscall(block);
}

int q9a_program(const char *args)
{
    int keep = 0, count = 0;
    while (*args && *args != '\r') {
        char name[64];
        unsigned n = 0;
        uint8_t block[Q9_IO_ATTACH_SIZE];
        while (*args == ' ') ++args;
        while (*args && *args != ' ' && *args != '\r') {
            if (n >= sizeof(name)-1) return 215;
            name[n++] = *args++;
        }
        if (!n) break;
        name[n] = 0;
        if (!DEINIT && n == 2 && name[0] == '-' && name[1] == 'k') {
            keep = 1;
            continue;
        }
        unsigned error = request(Q9_IO_ATTACH, (uintptr_t)name, block);
        if (error) return error;
        ++count;
        Q9_DevList *dev = (void *)(uintptr_t)q9_getle32(block, Q9_IO_ATTACH_DEV);
        /* Drop our lookup reference when the device was already pinned. */
        int pinned = dev->intended_users > dev->use_count + 1U;
        if (DEINIT || (keep && pinned)) {
            error = request(Q9_IO_DETACH, (uintptr_t)dev, block);
            if (error) return error;
            if (DEINIT && pinned) {
                error = request(Q9_IO_DETACH, (uintptr_t)dev, block);
                if (error) return error;
            }
        }
    }
    return count ? 0 : 225;
}
