/* Supervise the Bluetooth worker attached through shared IOMan. */
#include "q9rt.h"
#include "../../include/q9bluetooth.h"

static int serve(void)
{
    int path = q9_open(Q9_BT_DEVICE, Q9_UPDATE);
    if (path < 0) return -path;
    uint8_t status = Q9_BT_WORKER_PROTOCOL;
    int count = q9_write(path, &status, sizeof(status));
    if (count == sizeof(status)) {
        int ready = 0;
        do {
            count = q9_read(path, &status, sizeof(status));
            if (count != sizeof(status)) break;
            if (status != Q9_BT_DEVICE_IDLE && status != Q9_BT_DEVICE_READY) {
                count = -Q9_ERR_BMID;
                break;
            }
            if (!ready && status == Q9_BT_DEVICE_READY)
                q9_putln(Q9_PATH_STDOUT, "Bluetooth service ready");
            ready = status == Q9_BT_DEVICE_READY;
            count = q9_sleep(1);
        } while (!count);
    }
    int close_status = q9_close(path);
    if (count < 0) return -count;
    return close_status < 0 ? -close_status : Q9_ERR_NOTRDY;
}

#ifdef Q9_BT_PROGRAM_BUILDER
int q9a_program(const char *args) { (void)args; return serve(); }
#else
int32_t q9_main(void *state, const Q9X_ForkParam *params)
{
    (void)state;
    (void)params;
    return serve();
}
#if UINTPTR_MAX > 0xffffffffu
int32_t q9_main_native(const char *args, uint32_t length)
{
    (void)args;
    (void)length;
    return serve();
}
#endif
#endif
