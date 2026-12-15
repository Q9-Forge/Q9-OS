#include "memory.h"
/* Shared console transports for the recovery monitor and SCF. */
#include "q9_port.h"
#include "q9k_sysglob.h"
#include "q9k_string.h"
#include "q9driver.h"
#include "bcm_board.h"
#include "../../../driver/usb/bcm/host.h"
#include "windows.h"
#include "update.h"
#include "../../../driver/system/bcm/ram_update.h"

extern int64_t q9a_driver_dispatch(void *, uint64_t, uintptr_t, uintptr_t);
extern int zero_mailbox(volatile uint32_t *);
extern unsigned zero_usb_failure(void);
extern int zero_uart_read(void);
extern void zero_sd_info(void);
extern int zero_pic_test(void);
extern void zero_act(unsigned high);

static int active, ready, serial_banner;
static int usb(unsigned op, uintptr_t arg)
{
    return (int)q9a_driver_dispatch(NULL, op, arg, 0);
}
int64_t zero_mouse_event(void)
{
    return ready ? q9a_driver_dispatch(NULL, Q9D_MOUSE, 0, 0) : -1;
}
void zero_usb_poll(void)
{
    if (ready) usb(Q9D_POLL, 0);
}
extern void zero_uart_write(unsigned char c);
void zero_serial_put(unsigned char c)
{
    zero_uart_write(c);
    if (active) usb(Q9D_WRITE, c);
}
void zero_mirror(unsigned char c)
{
    zero_serial_put(c);
    if (!serial_banner) zero_video_put(c);
}
static void prompt(void)
{
    Q9X_KPrintf("zero> ");
}
static void banner(void)
{
    Q9X_KPrintf("\nQ9-OS/ARM32 Pi Zero | kernel test PASS\n"
                "Diagnostic monitor. Type help for commands.\n");
    prompt();
}
static struct editor {
    char line[256];
    unsigned used;
} editors[WM_COUNT];
static int previous_cr;
/* Use the monitor's command transport throughout the transfer. UART
 * permits exercising the same receiver and actual handoff in QEMU. */
static int update_usb;
static int send(const char *message)
{
    if (update_usb && !usb(Q9D_CONNECTED, 0)) return 0;
    Q9X_KPrintf("%s", message);
    return 1;
}
static int receive(unsigned char *p, unsigned left)
{
    uint32_t start = q9_bcm_millis();
    while (left) {
        if (q9_bcm_millis() - start >= 10000) return 0;
        if (update_usb) {
            usb(Q9D_POLL, 0);
            if (!usb(Q9D_CONNECTED, 0)) return 0;
            unsigned n = q9a_driver_dispatch(NULL, Q9D_RX_READ, (uintptr_t)p, left);
            if (n > left) return 0;
            p += n;
            left -= n;
        } else {
            int c = zero_uart_read();
            if (c >= 0) {
                *p++ = (unsigned char)c;
                --left;
            }
        }
    }
    return 1;
}

static void update(int from_usb)
{
    extern const unsigned char zero_jump_start[], zero_jump_end[];
    unsigned char *stage = (void *)Q9_UPDATE_STAGE;
    unsigned char *jump = (void *)Q9_UPDATE_JUMP;
    size_t len = (uintptr_t)zero_jump_end - (uintptr_t)zero_jump_start;
    update_usb = from_usb;
    if (!send("Q9UPDATE READY 1\n")) return;
    uint32_t size = q9_update_receive(stage, send, receive);
    if (!size || len > 4096) {
        if (from_usb) usb(Q9D_RX_CLEAR, 0);
        send("Q9UPDATE ERROR\n");
        return;
    }
    memcpy(jump, zero_jump_start, len);
    if (!send("Q9UPDATE BOOTING\n")) return;
    uint32_t start = q9_bcm_millis();
    while (ready && q9_bcm_millis() - start < 100)
        usb(Q9D_POLL, 0);
    Q9X_IrqDisable();
    if (ready) usb(Q9D_STOP, 0);
    q9_bcm_barrier();
    zero_publish_code();
    ((void (*)(const void *, unsigned, unsigned))jump)(stage, size, Q9_UPDATE_DEST);
    __builtin_unreachable();
}

static void command(char *line, int from_usb)
{
    if (!line[0] || zero_video_command(line)) return;
    if (!memcmp(line, "help", 5))
        Q9X_KPrintf("help  status  sdinfo  update  pic  video  reboot  echo TEXT\nwindows  window  display "
                    " gplist\n");
    else if (!memcmp(line, "sdinfo", 7))
        zero_sd_info();
    else if (!memcmp(line, "pic", 4))
        Q9X_KPrintf("ARM32 PIC %s\n", zero_pic_test() ? "FAIL" : "PASS");
    else if (!memcmp(line, "reboot", 7)) {
        Q9X_KPrintf("Restarting from SD\n");
        uint32_t start = q9_bcm_millis();
        while (ready && q9_bcm_millis() - start < 100)
            usb(Q9D_POLL, 0);
        if (ready) usb(Q9D_STOP, 0);
        Q9X_PlatformReset();
    } else if (!memcmp(line, "update", 7))
        update(from_usb);
    else if (!memcmp(line, "status", 7)) {
        Q9X_KPrintf("ticks %u at %u Hz, switches %u, arena free %u KiB, USB %s\n",
                    Q9X_g.sched.ticks, (uint32_t)Q9X_g.init.ticks_per_second, Q9X_g.switches,
                    (uint32_t)(Q9X_g.arena.free_size / 1024), q9_pi_usb_host() ? "host" : active ? "open" : "closed");
        if (q9_pi_usb_host()) Q9X_KPrintf("HID interfaces %u\n", q9_pi_host_devices());
        zero_video_status();
    } else if (!memcmp(line, "echo ", 5))
        Q9X_KPrintf("%s\n", line + 5);
    else
        Q9X_KPrintf("Unknown command. Type help.\n");
}
static void input(int c, int from_usb)
{
    if (c == '\n' && previous_cr) {
        previous_cr = 0;
        return;
    }
    previous_cr = c == '\r';
    c = zero_video_input(c);
    if (c < 0) return;
    struct editor *e = &editors[zero_video_focus()];
    if (previous_cr || c == '\n' || c == 3) {
        Q9X_KPrintf("\n");
        e->line[e->used] = 0;
        e->used = 0;
        if (c != 3) command(e->line, from_usb);
        if (!editors[zero_video_focus()].used)
            prompt();
        else if (from_usb) {
            serial_banner = 1;
            prompt();
            serial_banner = 0;
        }
    } else if (c == 8 || c == 127) {
        if (e->used) {
            --e->used;
            Q9X_KPrintf("\b \b");
        }
    } else if (c >= 32 && c < 127 && e->used < sizeof(e->line) - 1) {
        e->line[e->used++] = (char)c;
        Q9X_KPrintf("%c", c);
    }
}
/* Sample once per cycle. The pulse count stays stable during enumeration. */
static unsigned link_stage(void)
{
    if (q9_pi_usb_host()) return q9_pi_host_devices() ? 5 : 1;
    struct q9a_usb_status status;
    if (q9a_driver_dispatch(NULL, Q9D_STATUS, (uintptr_t)&status, sizeof(status))) return 6;
    if (status.connected) return 5;
    if (status.mounted) return 4;
    if (status.descriptors || status.setup_events) return 3;
    if (status.resets || status.enumerations) return 2;
    return 1;
}

static void console_start(void)
{
    const struct q9a_driver_services services = {.abi = Q9A_DRIVER_ABI, .mailbox = zero_mailbox};
    Q9X_IrqRestore(Q9X_EFLAGS_IF);
    int video = zero_video_start();
    if (video) Q9X_KPrintf("HDMI initialization failed at %u\n", (unsigned)video);
    ready = usb(Q9D_START, (uintptr_t)&services) == 0;
    Q9X_KPrintf("USB controller %s\n", ready ? "ready" : "failed");
}
void zero_monitor(void)
{
    console_start();
    int host = ready && q9_pi_usb_host();
    if (host) Q9X_KPrintf("USB host mode (keyboard and mouse)\n");
    unsigned stage = ready ? link_stage() : zero_usb_failure();
    Q9X_KPrintf("USB %s stage %u\n", ready ? "link" : "startup", stage);
    uint32_t start = q9_bcm_millis();
    banner();
    unsigned last = 2;
    for (;;) {
        if (ready) {
            usb(Q9D_POLL, 0);
            int connected = usb(Q9D_CONNECTED, 0);
            if (connected != active) {
                active = connected;
                previous_cr = 0;
                zero_video_reset_input();
                for (unsigned i = 0; i < WM_COUNT; ++i)
                    editors[i].used = 0;
                if (active) {
                    serial_banner = 1;
                    banner();
                    serial_banner = 0;
                }
            }
            if (active || host) {
                int c = usb(Q9D_READ, 0);
                if (c >= 0) input(c, active);
            }
        }
        int c = zero_uart_read();
        if (c >= 0) input(c, 0);
        uint32_t now = q9_bcm_millis();
        zero_video_poll(now);
        uint32_t ms = now - start;
        if (ms >= 6000) {
            start += 6000;
            ms -= 6000;
            if (ready) stage = link_stage();
        }
        /* One long marker for startup failure, two for a running controller.
         * Follow with a count of short flashes, without blocking USB polling. */
        unsigned on = ms < 700 || (ready && ms >= 950 && ms < 1650);
        if (ms >= 2100 && ms < 2100 + 400 * stage) on = (ms - 2100) % 400 < 170;
        unsigned high = !on;
        if (last != high) {
            zero_act(high);
            last = high;
        }
    }
}

#include "system.h"
extern int zero_window_call(unsigned op, uintptr_t a, unsigned unit);
extern void zero_usb_report(void);
void zero_host_status(void)
{
    if (!ready || !q9_pi_usb_host()) return;
    struct q9_pi_host_status s = q9_pi_host_status();
    zero_usb_report();
    Q9X_KPrintf("USB hubs %u devices %u keyboards %u mice %u\n",
                s.hubs, s.devices, s.keyboards, s.mice);
}
static void poll_console(void)
{
    zero_usb_poll();
    zero_video_poll(q9_bcm_millis());
    int c = zero_uart_read();
    if (ready) {
        active = usb(Q9D_CONNECTED,0);
        if (c < 0 && (active || q9_pi_usb_host())) c=usb(Q9D_READ,0);
    }
    if (c >= 0) zero_video_input(c);
}
void zero_system_console(void)
{
    extern struct q9a_driver_instance zero_disk(void);
    extern uint32_t Q9X_SvcFromSystem(uint8_t *);
    static struct arm_services s;
    console_start();
    if (ready && q9_pi_usb_host()) {
        /* Give an attached hub time to bring up keyboard and mouse before
         * SCF begins polling at the slower scheduler rate. Hotplug continues
         * through poll_console even when either device is absent. */
        zero_usb_report();
        uint32_t start = q9_bcm_millis();
        while (q9_bcm_millis() - start < 1500 && q9_pi_host_devices() < 2)
            zero_usb_poll();

    }
    Q9X_IrqDisable();
    s=(struct arm_services){(uint32_t (*)(void *))Q9X_SvcFromSystem,zero_window_call,poll_console,zero_disk()};
    __asm__ volatile("mcr p15,0,%0,c13,c0,4"::"r"(&s):"memory");
}
