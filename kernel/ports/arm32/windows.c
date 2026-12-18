/* Monitor bindings for the regular Q9 video and window drivers. */
#include "../../core/boot_output.h"
#include "q9_port.h"
#include "q9k_sysglob.h"
#include "q9k_string.h"
#include "q9driver.h"
#include "../../../driver/video/winman/defaults.h"
#include "bcm_board.h"
extern int64_t zero_mouse_event(void);
#include "windows.h"

#include "drivers.h"
extern const unsigned char _binary_console_fnt_start[], _binary_console_fnt_end[];
static struct q9a_driver_instance display, manager;
extern int zero_system_boot;
static int running, binary_output, key = -1;
static struct wm_status current;
static unsigned escape;
unsigned zero_video_focus(void)
{
    return current.focus;
}
void zero_video_reset_input(void)
{
    escape = 0;
}
static unsigned char pending[160];
static unsigned count;

static int64_t input(void *data, uint64_t op, uintptr_t a, uintptr_t b)
{
    (void)data;
    (void)a;
    (void)b;
    if (op == Q9D_MOUSE) return zero_mouse_event();
    if (op != Q9D_READ) return -1;
    int result = key;
    key = -1;
    return result;
}
static void release(void *area, size_t size)
{
    Q9X_ArenaFree(&Q9X_g.arena, area, size);
}
static int write_span(unsigned id, const void *bytes, unsigned length)
{
    struct q9a_output_span span = {bytes, length};
    return q9a_driver_call(&manager, Q9D_WRITE_SPAN, (uintptr_t)&span, id);
}
static void flush(void)
{
    if (!count) return;
    if (!current.graphics) write_span(current.focus, pending, count);
    count = 0;
}
void zero_video_put(unsigned char c)
{
    if (!running) return;
    pending[count++] = c;
    if (count == sizeof(pending) || c == '\n') flush();
}
static void focus(void)
{
    q9a_driver_call(&manager, Q9D_STATUS, (uintptr_t)&current, sizeof current);
}

void zero_video_status(void)
{
    if (running) {
        focus();
        Q9X_KPrintf("WinMan /w%u %ux%u %s\n", current.focus + 1, current.columns, current.rows,
                    current.graphics ? "graphics" : "text");
    }
}

void zero_video_poll(uint32_t now)
{
    static uint32_t last;
    if (!running || (now - last < 16 && key < 0)) return;
    last = now;
    flush();
    q9a_driver_call(&manager, Q9D_POLL, 0, now);
    focus();
}
/* USB CDC delivers terminal bytes. Let WinMan route them and process
 * shortcuts through its usual keyboard path, including cursor restart. */
int zero_video_input(int c)
{
    if (!running) return c;
    if (!zero_system_boot && c == 27) {
        escape = 1;
        return -1;
    }
    if (escape) {
        static const char ctrl_arrow[] = "[1;5";
        if (escape <= 4 && c == ctrl_arrow[escape - 1]) {
            ++escape;
            return -1;
        }
        unsigned state = escape;
        escape = 0;
        if (state == 5 && (c == 'C' || c == 'D'))
            c = c == 'C' ? WM_NEXT : WM_PREVIOUS;
        else if (state == 1 && (c == 'g' || c == 'G'))
            c = WM_GRID;
        else if (state == 1 && c == 's')
            c = WM_CASCADE;
        else if (state == 1 && c == 13)
            c = WM_MAX;
        else if (state == 1 && c >= '1' && c <= '4')
            c = WM_FIRST + c - '1';
        else
            return -1;
    }
    if (c == 14) c = WM_NEXT;
    if (c == 16) c = WM_PREVIOUS;
    if (c >= WM_FIRST) flush();
    key = c;
    zero_video_poll(q9_bcm_millis());
    if (zero_system_boot) return -1;
    return (int)q9a_driver_call(&manager, Q9D_READ, 0, current.focus);
}

static int64_t mirror(void *data, uint64_t op, uintptr_t a, uintptr_t b)
{
    (void)data;
    (void)b;
    if (op != Q9D_WRITE) return -1;
    zero_serial_put((uint8_t)a);
    return 0;
}

int zero_video_start(void)
{
    if (running) return 0;
    struct q9a_driver_services services = {.abi = Q9A_DRIVER_ABI, .mailbox = zero_property};
    if (bind_driver("vidpi", &display)) return 1;
    if (q9a_driver_call(&display, Q9D_START, (uintptr_t)&services, sizeof services)) return 2;
    if (bind_driver("winman", &manager)) return 3;
    struct wm_start start = {.devices = {.magic = Q9A_CONSOLE_DEVICES_MAGIC,
                                         .output = display,
                                         .input = {NULL, input},
                                         .mirror = {NULL, mirror},
                                         .allocate = Q9X_KAlloc,
                                         .release = release}};
    start.attach_on_open = start.preserve_primary = zero_system_boot;
    if (q9a_driver_call(&manager, Q9D_START, (uintptr_t)&start, sizeof start)) return 4;
    if (write_span(0, _binary_console_fnt_start,
                   (uintptr_t)_binary_console_fnt_end - (uintptr_t)_binary_console_fnt_start))
        return 5;
    running = 1;
    focus();
    if (Q9_BOOT_DEBUG) Q9X_KPrintf("Q9-OS/ARM32 Pi Zero | WinMan 80x24\n");
    return 0;
}

static int64_t wm_query(unsigned op, uintptr_t a, uintptr_t b)
{
    return q9a_driver_call(&manager, op, a, b);
}
static int scripted;
static void wm_command_write(unsigned id, const char *bytes, unsigned length, int standard)
{
    if (!scripted && standard && !binary_output && length && bytes[0] != 27 &&
        id == current.focus) {
        for (unsigned i = 0; i < length; i++)
            zero_serial_put(bytes[i]);
    }
    write_span(id, bytes, length);
}
#include "../../../driver/video/winman/monitor.h"

static const struct {
    const char *name, *records;
} scripts[] = {
#include "window_scripts.inc"
    {NULL, NULL}};

static int run_script(const char *records)
{
    char line[128];
    scripted = 1;
    int result = 0;
    while (*records && !result) {
        unsigned n = 0;
        while (records[n] && records[n] != '\r' && n < sizeof(line) - 1) {
            line[n] = records[n];
            ++n;
        }
        if (records[n] != '\r') {
            result = 1;
            break;
        }
        line[n] = 0;
        records += n + 1;
        result = wm_demo_line(line, 0);
        zero_usb_poll();
    }
    scripted = 0;
    focus();
    return result;
}
int zero_video_command(char *line)
{
    if (wm_equal(line, "video")) {
        int stage = zero_video_start();
        if (stage)
            Q9X_KPrintf("HDMI initialization failed at %u\n", (unsigned)stage);
        else
            if (Q9_BOOT_DEBUG) Q9X_KPrintf("WinMan ready\n");
        return 1;
    }
    if (!running) return 0;
    flush();
    if (wm_equal(line, "windows")) {
        for (unsigned i = 0; scripts[i].name; i++)
            Q9X_KPrintf("%s%s", scripts[i].name, (i + 1) % 7 ? " " : "\n");
        Q9X_KPrintf("\nwindow /wN select | grid | size | mouse | title NAME | x y width height\n"
                    "Ctrl-N/P next/previous, Esc 1-4 select, Esc G grid, Esc Enter zoom\n");
        return 1;
    }
    for (unsigned i = 0; scripts[i].name; i++) {
        if (!wm_equal(line, scripts[i].name)) continue;
        if (run_script(scripts[i].records)) Q9X_KPrintf("Window procedure failed\n");
        return 1;
    }
    if (!memcmp(line, "echo ", 5)) {
        /* Plain echo also works on a serial-only boot. */
        unsigned i = 5;
        while (line[i] && line[i] != '>')
            ++i;
        if (!line[i]) return 0;
    }
    binary_output = !memcmp(line, "display ", 8);
    int result = wm_demo_line(line, current.focus);
    focus();
    binary_output = 0;
    if (result > 0) Q9X_KPrintf("Invalid window command\n");
    return result >= 0;
}

int zero_window_call(unsigned op, uintptr_t a, unsigned unit)
{
    if (op == Q9D_WINDOW_DEFAULTS) {
        struct q9a_window_defaults initial = wm_overlapping(unit);
        int result = (int)wm_query(op, (uintptr_t)&initial, unit);
        static int reported;
        if (!result && !unit && !reported) {
            extern void zero_host_status(void);
            reported = 1;
            zero_host_status();
        }
        return result;
    }
    if (op == Q9D_WRITE_RECORD && !unit) flush();
    return (int)wm_query(op, a, unit);
}
