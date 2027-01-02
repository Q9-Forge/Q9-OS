#include "q9rt.h"
#include "../../driver/tpm/tis.h"

static void hex(uint32_t number)
{
    static const char digits[] = "0123456789abcdef";
    char buffer[9];
    for (unsigned i = 0; i < 8; ++i) buffer[i] = digits[(number >> ((7 - i) * 4)) & 15];
    buffer[8] = 0;
    q9_puts(1, buffer);
}

int32_t q9_main_native(const char *args, uint32_t length)
{
    (void)args;
    (void)length;
    int path = q9_open("/tpm", Q9_READ);
    if (path < 0) return -path;
    struct q9_tpm_info info;
    int count = q9_read(path, &info, sizeof(info));
    q9_close(path);
    if (count != sizeof(info)) return count < 0 ? -count : Q9_ERR_NOTRDY;
    if (!(info.status & Q9_TPM_VENDOR_PRESENT)) {
        q9_putln(1, "PC TPM TIS interface not visible");
        return 0;
    }
    q9_puts(1, "TPM DID_VID 0x");
    hex(info.vendor_device);
    q9_putln(1, "");
    if (!(info.status & Q9_TPM_VERSION)) {
        q9_puts(1, "TPM 1.2 version query unavailable, result 0x");
        hex(info.version_result);
        q9_putln(1, "");
        if (info.transport_stage) {
            q9_puts(1, "TPM transport stage ");
            q9_putu32(1, info.transport_stage);
            q9_puts(1, " access 0x");
            hex(info.access);
            q9_putln(1, "");
        }
        return 0;
    }
    q9_puts(1, "TPM ");
    q9_putu32(1, info.major);
    q9_puts(1, ".");
    q9_putu32(1, info.minor);
    q9_puts(1, " firmware ");
    q9_putu32(1, info.firmware_major);
    q9_puts(1, ".");
    q9_putu32(1, info.firmware_minor);
    q9_putln(1, "");
    if (info.status & Q9_TPM_FLAGS) {
        q9_putln(1, info.disabled ? "TPM disabled" : "TPM enabled");
        q9_putln(1, info.deactivated ? "TPM deactivated" : "TPM activated");
    } else {
        q9_puts(1, "Permanent flags unavailable, result 0x");
        hex(info.flags_result);
        q9_putln(1, "");
    }
    return 0;
}
