#ifndef Q9_TPM_TIS_H
#define Q9_TPM_TIS_H

#include <stddef.h>
#include <stdint.h>

struct q9_tpm_bus {
    void *context;
    uint8_t (*read)(void *, unsigned);
    void (*write)(void *, unsigned, uint8_t);
    uint32_t (*millis)(void *);
};

enum { Q9_TPM_VENDOR_PRESENT = 1, Q9_TPM_VERSION = 2, Q9_TPM_FLAGS = 4 };
struct q9_tpm_info {
    uint32_t vendor_device, version_result, flags_result;
    uint8_t revision, status, major, minor, firmware_major, firmware_minor, disabled, deactivated;
    uint8_t access, transport_stage;
};

/* Read only TPM capabilities. No startup, ownership, provisioning or clear. */
void q9_tpm_probe(const struct q9_tpm_bus *, struct q9_tpm_info *);

#endif
