/* Boot the native disk profile using a UEFI linear framebuffer. */
#include "efi.h"
#include "e820.h"
#include "pc_video.h"
#include "../handoff.h"

#define PAGE_SIZE 4096U
#define SHIM_BASE 0x100000U
#define DISK_STAGE 0x200000U
#define STREAM 0x410000U
#define RESERVED_END PC_EFI_STACK
#define EFI_ALLOCATE_MAX_ADDRESS 1U
#define DISK_PAGES (0x100000U / PAGE_SIZE)
#define EFI_ALLOCATE_ADDRESS 2U
#define EFI_LOADER_CODE 1U
#define EFI_LOADER_DATA 2U
#define EFI_RUNTIME (UINT64_C(1) << 63)

extern const uint8_t q9_transition[], q9_transition_end[];
extern const uint8_t q9_disk_stage[], q9_disk_stage_end[];
extern const uint8_t q9_bootfile[], q9_bootfile_end[];
static _Alignas(8) uint8_t firmware_map[64 * 1024];

static const struct efi_guid graphics = {
    0x9042a9de, 0x23dc, 0x4a38, {0x96, 0xfb, 0x7a, 0xde, 0xd0, 0x80, 0x51, 0x6a}
};

static void outb(uint16_t port, uint8_t value)
{
    __asm__ volatile("outb %0,%1" :: "a"(value), "Nd"(port));
}

static unsigned inb(uint16_t port)
{
    uint8_t value;
    __asm__ volatile("inb %1,%0" : "=a"(value) : "Nd"(port));
    return value;
}

static void serial(const char *message)
{
    while (*message) {
        for (unsigned n = 0; n < 100000 && !(inb(0x3fd) & 32); ++n) {}
        outb(0x3f8, *message++);
    }
}

static void number(unsigned value)
{
    if (value >= 10) number(value / 10);
    char digit[] = {(char)('0' + value % 10), 0};
    serial(digit);
}

static void copy(void *destination, const void *source, size_t length)
{
    uint8_t *d = destination;
    const uint8_t *s = source;
    while (length--) *d++ = *s++;
}

static void clear(void *destination, size_t length)
{
    volatile uint8_t *d = destination;
    while (length--) *d++ = 0;
}

static int supported(const struct efi_gop_info *info, unsigned width, unsigned height)
{
    int xrgb = info->format == 1 ||
        (info->format == 2 && info->red == 0xff0000 &&
         info->green == 0xff00 && info->blue == 0xff && info->reserved == 0xff000000U);
    return xrgb && info->width == width && info->height == height &&
        info->stride >= width && info->stride <= 16384 / 4;
}

static int video_mode(struct efi_gop *gop, uint32_t mode,
                      unsigned width, unsigned height, struct pc_video *video)
{
    if (gop->mode->mode != mode && gop->set(gop, mode)) return 0;
    const struct efi_gop_mode *active = gop->mode;
    if (active->info_size < sizeof(*active->info) || !active->info ||
        !supported(active->info, width, height) || active->base > UINT32_MAX) return 0;
    *video = (struct pc_video){PC_VIDEO_MAGIC, (uint32_t)active->base,
                              active->info->stride * 4, width, height};
    return pc_video_valid(video) && active->size >= (size_t)video->pitch * height;
}

static int graphics_setup(struct efi_system *system, struct pc_video *video)
{
    struct efi_boot *boot = system->boot;
    struct efi_gop *gop = NULL;
    if (boot->handle_protocol(system->output_handle, &graphics, (void **)&gop) &&
        boot->locate_protocol(&graphics, NULL, (void **)&gop)) return 0;
    if (!gop || !gop->mode) return 0;

    uint32_t hd = UINT32_MAX, fallback = UINT32_MAX;
    serial("Q9 UEFI GOP modes (width x height / pixel format):\r\n");
    for (uint32_t mode = 0; mode < gop->mode->max_mode; ++mode) {
        struct efi_gop_info *info = NULL;
        size_t bytes = 0;
        if (gop->query(gop, mode, &bytes, &info)) continue;
        if (info && bytes >= sizeof(*info)) {
            number(info->width); serial("x"); number(info->height);
            serial("/"); number(info->format); serial(" ");
            if (supported(info, 1920, 1080) && hd == UINT32_MAX) hd = mode;
            if (supported(info, 1024, 768) && fallback == UINT32_MAX) fallback = mode;
        }
        if (info) boot->free_pool(info);
    }
    serial("\r\n");
    return (hd != UINT32_MAX && video_mode(gop, hd, 1920, 1080, video)) ||
        (fallback != UINT32_MAX && video_mode(gop, fallback, 1024, 768, video));
}

static unsigned convert_map(size_t bytes, size_t stride, const struct pc_video *video)
{
    struct mb_range *map = (void *)PC_EFI_MAP;
    unsigned count = 0;
    if (stride < sizeof(struct efi_memory) || bytes % stride) return 0;
    for (size_t offset = 0; offset < bytes; offset += stride) {
        struct efi_memory entry;
        copy(&entry, firmware_map + offset, sizeof(entry));
        /* Loader, boot-services and conventional memory are reclaimable. */
        if (entry.type < 1 || entry.type > 7 || entry.type == 5 || entry.type == 6 ||
            entry.attributes & EFI_RUNTIME || !entry.pages ||
            entry.pages > (UINT64_MAX - entry.base) / PAGE_SIZE) continue;
        uint64_t length = entry.pages * PAGE_SIZE;
        if (entry.base < (uint64_t)video->base + video->pitch * video->height &&
            video->base < entry.base + length) return 0;
        if (count && map[count - 1].base + map[count - 1].length == entry.base) {
            map[count - 1].length += length;
        } else {
            if (count == (PC_EFI_STACK - PC_EFI_MAP) / sizeof(*map) || count == 256) return 0;
            map[count++] = (struct mb_range){20, entry.base, length, 1};
        }
    }
    return count * sizeof(*map);
}

efi_status efi_main(void *handle, struct efi_system *system)
{
    size_t stage_size = (uintptr_t)q9_disk_stage_end - (uintptr_t)q9_disk_stage;
    size_t boot_size = (uintptr_t)q9_bootfile_end - (uintptr_t)q9_bootfile;
    size_t stub_size = (uintptr_t)q9_transition_end - (uintptr_t)q9_transition;
    if (!stage_size || stage_size > 65536 || !boot_size || boot_size > 0x100000 ||
        !stub_size || stub_size > PAGE_SIZE) return EFI_UNSUPPORTED;

    outb(0x3fb, 0x80); outb(0x3f8, 1); outb(0x3f9, 0); outb(0x3fb, 3);
    outb(0x3fa, 0xc7); outb(0x3fc, 3);
    struct pc_video video;
    if (!graphics_setup(system, &video)) {
        serial("Q9 UEFI: no compatible linear framebuffer\r\n");
        return EFI_UNSUPPORTED;
    }
    serial("Q9 UEFI GOP active "); number(video.width); serial("x"); number(video.height);
    serial(" pitch "); number(video.pitch); serial("\r\n");

    struct efi_boot *boot = system->boot;
    size_t pages = (RESERVED_END - SHIM_BASE) / PAGE_SIZE;
    uint64_t base = SHIM_BASE, video_page = (uintptr_t)PC_VIDEO;
    efi_status status = boot->allocate_pages(EFI_ALLOCATE_ADDRESS, EFI_LOADER_CODE, pages, &base);
    if (status) {
        serial("Q9 UEFI: could not reserve the native boot region\r\n");
        return status;
    }
    status = boot->allocate_pages(EFI_ALLOCATE_ADDRESS, EFI_LOADER_DATA, 1, &video_page);
    if (status) {
        serial("Q9 UEFI: could not reserve the video handoff page\r\n");
        boot->free_pages(base, pages);
        return status;
    }

    uint64_t disk_buffer = UINT32_MAX;
    status = boot->allocate_pages(EFI_ALLOCATE_MAX_ADDRESS, EFI_LOADER_DATA,
                                  DISK_PAGES, &disk_buffer);
    if (status) {
        boot->free_pages(video_page, 1);
        boot->free_pages(base, pages);
        return status;
    }

    clear((void *)SHIM_BASE, RESERVED_END - SHIM_BASE);
    *PC_VIDEO = video;
    copy((void *)DISK_STAGE, q9_disk_stage, stage_size);
    copy((void *)STREAM, q9_bootfile, boot_size);
    copy((void *)PC_EFI_TRAMPOLINE, q9_transition, stub_size);

    uint32_t *info = (void *)PC_EFI_INFO;
    uint32_t *module = info + 32;
    info[0] = 0x48 | PC_EFI_DISK_FLAG;
    info[PC_EFI_DISK_SLOT / sizeof(*info)] = (uint32_t)disk_buffer;
    info[5] = 1;
    info[6] = PC_EFI_INFO + 32 * sizeof(*info);
    info[12] = PC_EFI_MAP;
    module[0] = STREAM;
    module[1] = STREAM + (uint32_t)boot_size;

    for (unsigned attempt = 0; attempt < 2; ++attempt) {
        size_t bytes = sizeof(firmware_map), key, stride;
        uint32_t version;
        status = boot->get_map(&bytes, firmware_map, &key, &stride, &version);
        if (!status) {
            info[11] = convert_map(bytes, stride, &video);
            if (!info[11]) status = EFI_UNSUPPORTED;
        }
        if (status) {
            serial("Q9 UEFI: incompatible firmware memory map\r\n");
            if (!attempt) {
                boot->free_pages(disk_buffer, DISK_PAGES);
                boot->free_pages(video_page, 1);
                boot->free_pages(base, pages);
            }
            return status;
        }
        status = boot->exit_boot(handle, key);
        if (!status) {
            ((void (*)(void))PC_EFI_TRAMPOLINE)();
            __builtin_unreachable();
        }
        if (status != EFI_INVALID_PARAMETER) break;
    }
    return status;
}
