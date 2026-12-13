// WINMAN with VGA mode 3 fallback and translated set-1 keyboard, including firmware USB legacy input.
#include "q9scfdrv.h"
#include "q9io_abi.h"
#include "q9x86_svcnum.h"
#include "pc_video.h"
#include "q9driver.h"
#include "../../video/winman/window.h"

extern unsigned pc_kcall(void *);
static struct {
    volatile uint32_t *pixels;
    unsigned width, height, pitch, rgb_bytes;
} screen;
#include "../../video/common/window_display.h"
#include "../../video/common/font8x8_basic.h"

enum { COLS = 80, ROWS = 25, CELLS = COLS * ROWS };
typedef struct {
    unsigned pos, gp_header, gp_bytes, key_tail;
    uint8_t shift, ctrl, alt, caps, caps_down, extended, pause, pending, wrap, after_cr;
} Console;
static Console keyboard;
static struct q9a_driver_instance usb;

static uint8_t input(uint16_t port)
{
    uint8_t value;
    __asm__ volatile("inb %1,%0" : "=a"(value) : "Nd"(port));
    return value;
}

static void output(uint16_t port, uint8_t value)
{
    __asm__ volatile("outb %0,%1" :: "a"(value), "Nd"(port));
}

static void cursor(unsigned pos)
{
    output(0x3d4, 14);
    output(0x3d5, pos >> 8);
    output(0x3d4, 15);
    output(0x3d5, pos);
}

static void clear_from(unsigned offset)
{
    volatile uint16_t *screen = (volatile uint16_t *)0xb8000;
    while (offset < CELLS)
        screen[offset++] = 0x0720;
}

static uint32_t vga_init(Console *s)
{
    s->gp_header = s->gp_bytes = 0;
    s->pos = s->after_cr = s->wrap = s->pending = s->extended = s->pause = 0;
    s->shift = s->ctrl = s->caps = s->caps_down = 0;
    clear_from(0);
    cursor(0);
    return 0;
}

static void advance(Console *s)
{
    volatile uint16_t *screen = (volatile uint16_t *)0xb8000;
    if (s->pos >= CELLS) {
        for (unsigned i = 0; i < CELLS - COLS; ++i)
            screen[i] = screen[i + COLS];
        clear_from(CELLS - COLS);
        s->pos -= COLS;
    }
}

static uint32_t vga_write(Console *s, uint8_t ch)
{
    volatile uint16_t *screen = (volatile uint16_t *)0xb8000;
    /* A VBE boot bank can fall back to hardware text. Consume GPLoad
     * records from the same startup script without printing bitmap data. */
    if (s->gp_bytes && !s->gp_header) {
        --s->gp_bytes;
        return 0;
    }
    if (s->gp_header == 1 && ch != 0x2b) s->gp_header = 0;
    if (s->gp_header) {
        if (s->gp_header == 9) s->gp_bytes = (unsigned)ch << 8;
        if (s->gp_header == 10) s->gp_bytes |= ch;
        if (++s->gp_header == 11) s->gp_header = 0;
        return 0;
    }
    if (ch == 27) {
        s->gp_header = 1;
        return 0;
    }
    // Raw Q9 records end in CR. Cooked SCF output may append LF.
    unsigned paired = s->after_cr && ch == '\n';
    s->after_cr = ch == '\r';
    if (paired)
        return 0;
    if (ch == '\r' || ch == '\n') {
        s->pos += COLS - s->pos % COLS;
        advance(s);
    } else if (ch == '\b') {
        if (!s->wrap && s->pos)
            --s->pos;
    } else if (ch == '\f') {
        clear_from(0);
        s->pos = 0;
    } else if (ch >= ' ' || ch == '\t') {
        // Defer wrapping until another printable character arrives. An
        // 80-column line followed by SCF's CR/LF advances only one row.
        if (s->wrap) {
            ++s->pos;
            advance(s);
        }
        unsigned n = ch == '\t' ? 8 - s->pos % 8 : 1;
        while (n--) {
            screen[s->pos] = 0x0700 | (ch == '\t' ? ' ' : ch);
            s->wrap = s->pos % COLS == COLS - 1;
            if (!s->wrap)
                ++s->pos;
        }
        cursor(s->pos);
        return 0;
    } else {
        return 0;
    }
    s->wrap = 0;
    cursor(s->pos);
    return 0;
}

static unsigned decode(Console *s, uint8_t byte)
{
    static const char plain[] =
        "\0\0331234567890-=\b\tqwertyuiop[]\r\0asdfghjkl;'\x60\0\\zxcvbnm,./\0*\0 ";
    static const char shifted[] =
        "\0\033!@#$%^&*()_+\b\tQWERTYUIOP{}\r\0ASDFGHJKL:\"\x7e\0|ZXCVBNM<>?\0*\0 ";
    _Static_assert(sizeof(plain) == 59 && sizeof(shifted) == 59, "set-1 tables");
    if (s->pause) {
        --s->pause;
        return 0;
    }
    if (byte == 0xe1) {
        s->pause = 5;
        return 0;
    }
    if (byte == 0xe0) {
        s->extended = 1;
        return 0;
    }
    unsigned extended = s->extended;
    s->extended = 0;
    unsigned key = byte & 0x7f, up = byte & 0x80;
    if (key == 0x1d) {
        unsigned bit = 1U << extended;
        s->ctrl = up ? s->ctrl & ~bit : s->ctrl | bit;
    } else if (key == 0x38) {
        unsigned bit = 1U << extended;
        s->alt = up ? s->alt & ~bit : s->alt | bit;
    } else if (!up && screen.pixels && s->alt) {
        if (key >= 0x3b && key <= 0x3e) return WM_FIRST + key - 0x3b;
        switch (key) {
        case 0x48: return WM_UP;
        case 0x50: return WM_DOWN;
        case 0x4d: return WM_RIGHT;
        case 0x4b: return WM_LEFT;
        case 0x0f: return s->shift ? WM_PREVIOUS : WM_NEXT;
        case 0x1c: return WM_MAX;
        case 0x1f: return WM_CASCADE;
        case 0x22: return WM_GRID;
        case 0x32: return WM_MOSAIC;
        case 0x23: return WM_HORIZONTAL;
        case 0x2f: return WM_VERTICAL;
        case 0x14: return WM_TEXT;
        case 0x05: return WM_40;
        case 0x09: return WM_80;
        case 0x02: return WM_NATIVE;
        }
    } else if (extended) {
        if (!up && screen.pixels && s->ctrl && key == 0x4d) return WM_NEXT;
        if (!up && screen.pixels && s->ctrl && key == 0x4b) return WM_PREVIOUS;
        if (!up && (key == 0x48 || key == 0x50 || key == 0x4d || key == 0x4b)) {
            /* Same CSI arrow sequences as the USB HID keyboard. */
            unsigned direction = key == 0x48 ? 'A' : key == 0x50 ? 'B' : key == 0x4d ? 'C' : 'D';
            s->key_tail = '[' | (direction << 8);
            return 27;
        }
        if (!up && key == 0x1c) return '\r';
        if (!up && key == 0x35) return '/';
        if (!up && key == 0x53) return '\b';
    } else if (!up && screen.pixels && key >= 0x3b && key <= 0x44) {
        return WM_F1 + key - 0x3b;
    } else if (key == 0x2a || key == 0x36) {
        unsigned bit = key == 0x2a ? 1 : 2;
        s->shift = up ? s->shift & ~bit : s->shift | bit;
    } else if (key == 0x3a) {
        if (!up && !s->caps_down) s->caps ^= 1;
        s->caps_down = !up;
    } else if (!up && key < sizeof(plain) - 1) {
        uint8_t c = plain[key];
        unsigned upper = s->shift != 0;
        if (c >= 'a' && c <= 'z') {
            if (s->ctrl) return c & 31;
            upper ^= s->caps;
        }
        return upper ? shifted[key] : c;
    }
    return 0;
}

static int get_key(void)
{
    if (keyboard.key_tail) {
        int ch = keyboard.key_tail & 255;
        keyboard.key_tail >>= 8;
        return ch;
    }
    for (unsigned n = 0; n < 16; ++n) {
        uint8_t status = input(0x64);
        if ((status & 0x21) != 1) break;
        uint8_t byte = input(0x60);
        if (!(status & 0xc0)) {
            unsigned key = decode(&keyboard, byte);
            if (key) return key;
        }
    }
    return -1;
}

static int64_t physical(void *ctx, uint64_t op, uintptr_t a, uintptr_t b)
{
    (void)ctx;
    switch (op) {
    case Q9D_GRID: return grid(a);
    case Q9D_VIEWPORT: return (cell_height << 16) | cell_width;
    case Q9D_BLIT: return b == sizeof(struct wm_span) ? blit((void *)a) : -1;
    case Q9D_RASTER: return b == sizeof(struct wm_raster) ? raster((void *)a) : -1;
    case Q9D_POINTER: return b == sizeof(struct wm_pointer) ? set_pointer((void *)a) : -1;
    case Q9D_MOUSE: return q9a_driver_call(&usb, Q9D_MOUSE, 0, 0);
    case Q9D_READ: {
        int key = get_key();
        return key < 0 ? q9a_driver_call(&usb, Q9D_READ, 0, 0) : key;
    }
    default: return -1;
    }
}

static void *gp_memory(unsigned code, void *ptr, size_t size)
{
    uint32_t block[Q9X_PB_MAXSIZE / 4] = {0};
    block[0] = code | (Q9X_SVC_EDITION << 16);
    block[Q9X_PB_PARAMSIZE / 4] = sizeof(block);
    block[Q9X_MEM_PTR / 4] = (uintptr_t)ptr;
    block[Q9X_MEM_SIZE / 4] = size;
    return pc_kcall(block) ? 0 : (void *)block[Q9X_MEM_PTR / 4];
}

static void *gp_alloc(size_t size)
{
    uint8_t *p = gp_memory(Q9_SVC_SRQMEM, 0, size);
    if (p) for (size_t i = 0; i < size; ++i) p[i] = 0;
    return p;
}

static void gp_free(void *p, size_t size)
{
    gp_memory(Q9_SVC_SRTMEM, p, size);
}

static unsigned attached;
static Q9_ModuleHeader *manager, *host;
static struct q9a_driver_instance instance;

static void unlink_module(Q9_ModuleHeader *module)
{
    uint32_t block[Q9X_PB_MAXSIZE / 4] = {0};
    block[0] = Q9_SVC_UNLINK | (Q9X_SVC_EDITION << 16);
    block[Q9X_PB_PARAMSIZE / 4] = sizeof(block);
    block[Q9X_UNLINK_HEAD / 4] = (uintptr_t)module;
    pc_kcall(block);
}

static Q9_ModuleHeader *link_module(const char *name, unsigned type)
{
    uint32_t block[Q9X_PB_MAXSIZE / 4] = {0};
    block[0] = Q9_SVC_LINK | (Q9X_SVC_EDITION << 16);
    block[Q9X_PB_PARAMSIZE / 4] = sizeof(block);
    block[Q9X_LINK_NAME / 4] = (uintptr_t)name;
    block[Q9X_LINK_TYLAN / 4] = type << 8;
    if (pc_kcall(block)) return 0;
    Q9_ModuleHeader *m = (void *)block[Q9X_LINK_HEAD / 4];
    if (!m) return 0;
    if (m->size <= sizeof(*m) + 4 || m->exec < sizeof(*m) || m->exec >= m->size - 4) {
        unlink_module(m);
        return 0;
    }
    return m;
}

static int wm(unsigned op, uintptr_t arg, unsigned unit)
{
    return (int)q9a_driver_call(&instance, op, arg, unit);
}

/* Nested drivers have their own PIC instance and zero-filled static area. */
static int load_driver(const char *name, Q9_ModuleHeader **module,
                       struct q9a_driver_instance *driver)
{
    Q9_ModuleHeader *m = link_module(name, Q9_MT_DEVDRVR);
    if (!m) return -1;
    uint8_t *image = m->data >= m->size - 4 ? gp_alloc(m->data) : 0;
    if (!image) { unlink_module(m); return -1; }
    for (unsigned i = 0; i < m->size - 4; ++i)
        image[i] = ((const uint8_t *)m)[i];
    *module = m;
    driver->data = image;
    driver->entry = (q9a_driver_entry)(image + m->exec);
    return 0;
}

static void unload_driver(Q9_ModuleHeader **module, struct q9a_driver_instance *driver)
{
    if (!driver->entry) return;
    /* Quarantine the DMA arena if the host failed to halt. */
    if (!q9a_driver_call(driver, Q9D_STOP, 0, 0))
        gp_free(driver->data, (*module)->data);
    unlink_module(*module);
    driver->data = 0;
    driver->entry = 0;
    *module = 0;
}

static void stop_manager(void)
{
    unload_driver(&manager, &instance);
    unload_driver(&host, &usb);
    screen.pixels = 0;
}

static int start_manager(struct wm_start *console)
{
    if (load_driver("winman", &manager, &instance)) goto fail;
    if (!load_driver("usbpc", &host, &usb) && q9a_driver_call(&usb, Q9D_START, 0, 0))
        unload_driver(&host, &usb);
    console->keyboard_only = !usb.entry;
    if (wm(Q9D_START, (uintptr_t)console, sizeof(*console))) goto fail;
    return 0;
fail:
    stop_manager();
    return -1;
}

static void poll_console(void)
{
    uint32_t now = usb.entry ? (uint32_t)q9a_driver_call(&usb, Q9D_POLL, 0, 0) : 0;
    wm(Q9D_POLL, 0, now);
}

uint32_t pc_init(void *globals, Q9_DevList *dev)
{
    (void)globals;
    const struct pc_video *v = PC_VIDEO;
    if (v->magic != PC_VIDEO_MAGIC || !pc_video_valid(v))
        return dev->unit ? 221 : vga_init(&keyboard);
    if (dev->unit >= WM_COUNT) return 221;
    if (!attached) {
        screen.pixels = (volatile uint32_t *)v->base;
        screen.width = v->width;
        screen.height = v->height;
        screen.pitch = v->pitch / 4;
        struct wm_start console = {0};
        console.attach_on_open = console.preserve_primary = 1;
        console.devices.magic = Q9A_CONSOLE_DEVICES_MAGIC;
        console.devices.input.entry = console.devices.output.entry = physical;
        console.devices.allocate = gp_alloc;
        console.devices.release = gp_free;
        if (start_manager(&console)) return 221;
    }
    unsigned id = dev->unit;
    struct q9a_window_defaults defaults = {2, 0, 0, 80, 24, 15, 0, 11, 0, 0xcc01};
    if (id >= 4) {
        unsigned column = id % WM_ACROSS, row = id / WM_ACROSS;
        defaults = (struct q9a_window_defaults){255, column * 16, row * 4,
            60, 26, 15, id % 7 + 1, 11, 0, 0xcc01};
    } else if (id) {
        static const uint8_t backgrounds[] = {0, 1, 5, 3};
        defaults = (struct q9a_window_defaults){255, 16 * id, 5 * id,
            76, 28, 15, backgrounds[id], 11, 0, 0xcc01};
    }
    if (wm(Q9D_WINDOW_DEFAULTS, (uintptr_t)&defaults, id)) {
        if (!attached) stop_manager();
        return 225;
    }
    attached |= 1U << id;
    return 0;
}

uint32_t pc_term(void *globals, Q9_DevList *dev)
{
    (void)globals;
    if (screen.pixels) {
        if (dev->unit) wm(Q9D_WINDOW_END, 0, dev->unit);
        attached &= ~(1U << dev->unit);
        if (!attached) stop_manager();
    }
    return 0;
}

uint32_t pc_write(void *globals, Q9_DevList *dev, uint8_t ch)
{
    (void)globals;
    if (!screen.pixels) return vga_write(&keyboard, ch);
    return wm(Q9D_WRITE_RECORD, ch, dev->unit) ? 225 : 0;
}

int32_t pc_ready(void *globals, Q9_DevList *dev)
{
    (void)globals;
    if (screen.pixels) {
        poll_console();
        return wm(Q9D_RX_COUNT, 0, dev->unit);
    }
    if (!keyboard.pending) {
        int key = get_key();
        if (key > 0) keyboard.pending = key;
    }
    return keyboard.pending != 0;
}

int32_t pc_read(void *globals, Q9_DevList *dev)
{
    if (!pc_ready(globals, dev)) return Q9_SCFDRV_AGAIN;
    if (screen.pixels) return wm(Q9D_READ, 0, dev->unit);
    int32_t ch = keyboard.pending;
    keyboard.pending = 0;
    return ch;
}

uint32_t pc_getstat(void *globals, Q9_DevList *dev, uint16_t code, void *param)
{
    (void)globals;
    if (!param) return 225;
    if (code == Q9A_SS_WSIZE) {
        *(uint32_t *)param = screen.pixels ? wm(Q9D_GRID, 0, dev->unit) : (80 | (25 << 16));
        return 0;
    }
    if (screen.pixels && code == Q9A_SS_MOUSE) {
        poll_console();
        return wm(Q9D_MOUSE, (uintptr_t)param, sizeof(struct q9a_mouse_state));
    }
    if (screen.pixels && code == Q9A_SS_CANVAS_MOUSE) {
        poll_console();
        return wm(Q9D_CANVAS_MOUSE, (uintptr_t)param, dev->unit);
    }
    if (screen.pixels && code == Q9A_SS_GPLIST)
        return wm(Q9D_GP_LIST, (uintptr_t)param, sizeof(struct q9a_gp_list));
    return 0xd0;
}
