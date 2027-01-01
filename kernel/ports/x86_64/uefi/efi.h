#ifndef Q9_X64_EFI_H
#define Q9_X64_EFI_H

#include <stddef.h>
#include <stdint.h>

typedef size_t efi_status;
#define EFI_ERROR(n) ((SIZE_MAX ^ (SIZE_MAX >> 1)) | (n))
#define EFI_INVALID_PARAMETER EFI_ERROR(2)
#define EFI_UNSUPPORTED EFI_ERROR(3)
#define EFI_OUT_OF_RESOURCES EFI_ERROR(9)

struct efi_header {
    uint64_t signature;
    uint32_t revision, size, crc, reserved;
};

struct efi_guid {
    uint32_t a;
    uint16_t b, c;
    uint8_t d[8];
};

struct efi_boot {
    struct efi_header header;
    void *raise_tpl, *restore_tpl;
    efi_status (*allocate_pages)(uint32_t, uint32_t, size_t, uint64_t *);
    efi_status (*free_pages)(uint64_t, size_t);
    efi_status (*get_map)(size_t *, void *, size_t *, size_t *, uint32_t *);
    void *allocate_pool;
    efi_status (*free_pool)(void *);
    void *before_handle_protocol[9];
    efi_status (*handle_protocol)(void *, const struct efi_guid *, void **);
    void *before_exit_boot[9];
    efi_status (*exit_boot)(void *, size_t);
    void *before_locate_handles[9];
    efi_status (*locate_handles)(uint32_t, const struct efi_guid *, void *, size_t *, void ***);
    efi_status (*locate_protocol)(const struct efi_guid *, void *, void **);
};

struct efi_text_output {
    void *reset;
    efi_status (*write)(struct efi_text_output *, const uint16_t *);
};

struct efi_system {
    struct efi_header header;
    void *vendor;
    uint32_t revision;
    void *input_handle, *input, *output_handle;
    struct efi_text_output *output;
    void *error_handle, *error_output, *runtime;
    struct efi_boot *boot;
};

struct efi_gop_info {
    uint32_t version, width, height, format;
    uint32_t red, green, blue, reserved;
    uint32_t stride;
};

struct efi_gop_mode {
    uint32_t max_mode, mode;
    struct efi_gop_info *info;
    size_t info_size;
    uint64_t base;
    size_t size;
};

struct efi_gop {
    efi_status (*query)(struct efi_gop *, uint32_t, size_t *, struct efi_gop_info **);
    efi_status (*set)(struct efi_gop *, uint32_t);
    void *blt;
    struct efi_gop_mode *mode;
};

struct efi_memory {
    uint32_t type, padding;
    uint64_t base, virtual_start, pages, attributes;
};

_Static_assert(offsetof(struct efi_system, boot) == (sizeof(void *) == 4 ? 60 : 96), "UEFI system table");
_Static_assert(offsetof(struct efi_boot, handle_protocol) == 24 + 16 * sizeof(void *), "UEFI handle services");
_Static_assert(offsetof(struct efi_boot, exit_boot) == 24 + 26 * sizeof(void *), "UEFI exit service");
_Static_assert(offsetof(struct efi_boot, locate_handles) == 24 + 36 * sizeof(void *), "UEFI handles lookup");
_Static_assert(offsetof(struct efi_boot, locate_protocol) == 24 + 37 * sizeof(void *), "UEFI locate service");
_Static_assert(sizeof(struct efi_gop_info) == 36, "UEFI GOP mode information");
_Static_assert(offsetof(struct efi_gop_mode, base) == (sizeof(void *) == 4 ? 16 : 24), "UEFI GOP framebuffer");
_Static_assert(sizeof(struct efi_memory) == 40, "UEFI memory descriptor");
#endif
