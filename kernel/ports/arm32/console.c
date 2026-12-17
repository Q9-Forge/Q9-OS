#include "memory.h"
/* Shared console transports for the recovery monitor and SCF. */
#include "q9_port.h"
#include "q9k_sysglob.h"
#include "q9k_load.h"
#include "q9k_string.h"
#include "q9driver.h"
#include "bcm_board.h"
#include "../../../driver/usb/bcm/host.h"
#include "windows.h"
#include "drivers.h"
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
enum { UPDATE_UART, UPDATE_CDC, UPDATE_HOST };
static int update_usb;
#ifdef Q9_USB_SERIAL_ID
static int host_send(const char *message)
{
    unsigned n=strlen(message);
    if(q9a_driver_dispatch(NULL,Q9D_TX_WRITE,(uintptr_t)message,n)!=n) return 0;
    return usb(Q9D_TX_FLUSH,0)>=0;
}
#endif
static int send(const char *message)
{
#ifdef Q9_USB_SERIAL_ID
    if (update_usb==UPDATE_HOST) return host_send(message);
#endif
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
            if (update_usb==UPDATE_CDC && !usb(Q9D_CONNECTED, 0)) return 0;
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
/* /term replaces the early framebuffer when SCF opens it. Retain the
 * probe line until the primary window has installed its defaults. */
#include "q9firmware.h"
extern unsigned zero_firmware_read(const char *,void *,unsigned);
static char radio_report[768];
static unsigned report_length;
static void record_radio(unsigned char c)
{
    if (c != '\r' && report_length + 1 < sizeof radio_report)
        radio_report[report_length++] = (char)c;
}
void zero_host_status(void)
{
    Q9X_KPrintf("SDHOST: /dd mounted\n");
    if (!ready || !q9_pi_usb_host()) return;
    struct q9_pi_host_status s = q9_pi_host_status();
    zero_usb_report();
    Q9X_KPrintf("USB hubs %u devices %u keyboards %u mice %u\n",
                s.hubs, s.devices, s.keyboards, s.mice);
    uint32_t ids[6];
    unsigned count=q9_pi_host_ids(ids,6);
#ifdef Q9_USB_SERIAL_ID
    Q9X_KPrintf("USB serial update: %s\n",q9_pi_host_serial()>=0?"ready at boot":"no unique adapter");
#endif
    if(count) {
        Q9X_KPrintf("USB VID:PID");
        for(unsigned i=0;i<count;i++) Q9X_KPrintf(" %04x:%04x",ids[i]>>16,ids[i]&65535);
        Q9X_KPrintf("\n");
    }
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
#if defined(Q9_WIFI_TEST) || defined(Q9_WIFI_SD_PROFILE)
#include "q9k_fmt.h"
#include "q9wifi.h"
extern int q9_net_attach(struct q9a_driver_instance,uint32_t (*)(void),uint32_t *);

#ifdef Q9_WIFI_TEST
/* Read the physical USB keyboard directly. No terminal echo, shell
 * history, UART input or timeout into the shell while entering a secret. */
static int private_line(uint8_t *p,unsigned min,unsigned max)
{
    unsigned n=0;
    for(;;) {
        zero_usb_poll();
        int c=q9_pi_host_key();
        if(c<0) continue;
        if(c==27 || c==3) return -1;
        if(c==8 || c==127) { if(n) p[--n]=0;continue; }
        if(c=='\r' || c=='\n') {
            if(!n) continue;
            if(n>=min) return (int)n;
            q9_clear_private(p,max);
            n=0;
            Q9X_KPrintf("\nToo short. Re-enter this field (hidden):\n");
        } else if(c>=32 && c<=126) {
            if(n<max) p[n++]=(uint8_t)c;
            else {
                q9_clear_private(p,max);
                Q9X_KPrintf("\nToo long. Press Return to clear.\n");
                for(;;) {
                    zero_usb_poll();
                    c=q9_pi_host_key();
                    if(c==27 || c==3) return -1;
                    if(c=='\r' || c=='\n') break;
                }
                n=0;
                Q9X_KPrintf("Re-enter this field (hidden):\n");
            }
        }
    }
}
#endif
static void net_char(void *ctx,char c)
{
    (void)ctx;
    record_radio(c);
}
static void net_report(const char *fmt,...)
{
    va_list ap;
    va_start(ap,fmt);
    Q9X_VFormat(net_char,0,fmt,ap);
    va_end(ap);
}
#ifdef Q9_NETCHECK_SERIAL
/* Collect the address during the existing USB update window, while the
 * host is polled continuously. Never retain it across a restart. */
static uint32_t test_peer;
static uint8_t pairing_data[32];
static int have_digest,have_terminal;
static void receive_test_peer(int request)
{
    uint8_t msg[44];
    int terminal=request=='t',module=request=='m';
    unsigned length=module||terminal?sizeof msg:12;
    if(!host_send(terminal?"Q9NET TERM 1\n":module?"Q9NET MODULE 1\n":"Q9NET PEER 2\n")) return;
    update_usb=UPDATE_HOST;
    int ok=receive(msg,length);
    update_usb=0;
    if(!ok || memcmp(msg,terminal?"TRM1":module?"MOD1":"PEER",4) ||
       q9_crc32(msg,length-4)!=update_le32(msg+length-4)) {
        q9_clear_private(msg,sizeof msg);
        host_send("Q9NET FRAME ERROR\n");
        return;
    }
    test_peer=update_le32(msg+4);
    have_digest=module;
    have_terminal=terminal;
    if(module || terminal) memcpy(pairing_data,msg+8,sizeof pairing_data);
    q9_clear_private(msg,sizeof msg);
    host_send("Q9NET FRAME OK\n");
}
static void pair_test_peer(void)
{
    extern uint32_t q9_net_bench(uint32_t,const uint8_t *);
    if(!test_peer || q9_pi_host_serial()<0) return;
    uint8_t msg[12];
    extern void q9_net_terminal_key(const uint8_t *);
    uint32_t address=q9_net_bench(test_peer,have_digest?pairing_data:NULL);
    if(address && have_terminal) {
        q9_net_terminal_key(pairing_data);
#ifdef Q9_TEST_WIFI_SD
        extern void test_terminal_start(void);
        test_terminal_start();
#endif
    }
    q9_clear_private(pairing_data,sizeof pairing_data);
    test_peer=0;
    if(!address) { host_send("Q9NET DIFFERENT SUBNET\n");return; }
    memcpy(msg,"ZERO",4);
    memcpy(msg+4,&address,4);
    uint32_t crc=q9_crc32(msg,8);
    memcpy(msg+8,&crc,4);
    if(q9a_driver_dispatch(NULL,Q9D_TX_WRITE,(uintptr_t)msg,sizeof msg)!=sizeof msg) return;
    usb(Q9D_TX_FLUSH,0);
    uint32_t start=q9_bcm_millis();
    while(q9_bcm_millis()-start<80) zero_usb_poll();
    net_report(have_terminal?"Terminal paired. Type q9term for two lab shells.\n":have_digest?"Module peer configured. Type netget with module name.\n":"Test peer configured. Type netcheck.\n");
}
#endif
static void connect_station(struct q9a_driver_instance *wifi,struct q9_wifi_join *join)
{
    Q9X_KPrintf("\nJoining...\n");
    int rc=q9a_driver_call(wifi,Q9D_CONTROL,(uintptr_t)join,sizeof *join);
    q9_clear_private(join,sizeof *join);
    if(rc) return;
    uint32_t lease=0;
    Q9X_KPrintf("WPA2 authenticated. Requesting DHCP lease...\n");
    rc=q9_net_attach(*wifi,q9_bcm_millis,&lease);
    if(rc) net_report("Network startup failed, error %d\n",rc);
    else {
        net_report("DHCP ACK, lease %u seconds. netd ready. Type ping.\n",lease);
#ifdef Q9_NETCHECK_SERIAL
        pair_test_peer();
#endif
    }
}
static void net_test(struct q9a_driver_instance *wifi)
{
    if(q9a_driver_call(wifi,Q9D_STATUS,0,0)!=1) return;
    struct q9_wifi_join join={0};
#ifdef Q9_WIFI_SD_PROFILE
    extern int zero_wifi_profile(struct q9_wifi_join *);
    if(zero_wifi_profile(&join)) {
        if(q9a_driver_call(wifi,Q9D_STATUS,(uintptr_t)&join,sizeof join)==1) {
            connect_station(wifi,&join);
            return;
        }
        q9_clear_private(&join,sizeof join);
    }
#endif
#ifdef Q9_WIFI_TEST
    if(!ready || !q9_pi_usb_host() || !q9_pi_host_status().keyboards) return;
    Q9X_KPrintf("\nWi-Fi test: press J to join WPA2 or Return to skip (90 seconds).\n");
    uint32_t started=q9_bcm_millis();
    int c=-1;
    while(q9_bcm_millis()-started<90000) {
        zero_usb_poll();
        c=q9_pi_host_key();
        if(c=='j' || c=='J' || c==27 || c=='\r') break;
    }
    if(c!='j' && c!='J') return;
    q9_pi_host_no_repeat(1);
    Q9X_KPrintf("USB keyboard only. Both fields hidden. Esc cancels.\n");
    int n;
    for(;;) {
        Q9X_KPrintf("SSID (hidden):\n");
        n=private_line(join.ssid,1,sizeof join.ssid);
        if(n<0) goto cancel;
        join.ssid_len=n;
        if(q9a_driver_call(wifi,Q9D_STATUS,(uintptr_t)&join,sizeof join)==1) break;
        q9_clear_private(&join,sizeof join);
        Q9X_KPrintf("No exact scan match. Check spelling and case, or Esc to cancel.\n");
    }
    Q9X_KPrintf("Scan match. WPA2 passphrase (hidden, 8-63 ASCII):\n");
    n=private_line(join.key,8,sizeof join.key);
    if(n<0) goto cancel;
    join.key_len=n;
    q9_pi_host_no_repeat(0);
    connect_station(wifi,&join);
    return;
cancel:
    q9_pi_host_no_repeat(0);
    q9_clear_private(&join,sizeof join);
    Q9X_KPrintf("\nJoin cancelled.\n");
#endif
}
#else
#define net_test(wifi) ((void)0)
#endif
static void probe_radio(void)
{
    struct q9a_driver_instance wifi={0};
    struct q9a_driver_services services={Q9A_DRIVER_ABI,zero_property,record_radio};
#ifdef Q9_TEST_WIFI_SD
    extern int64_t synthetic_station(void *,uint64_t,uintptr_t,uintptr_t);
    wifi.entry=synthetic_station;
    net_test(&wifi);
    return;
#endif
    if (bind_driver("wifipi",&wifi)) return;
    struct q9_firmware_source source={zero_firmware_read,(void *)Q9_UPDATE_STAGE,Q9_UPDATE_LIMIT};
    if (!q9a_driver_call(&wifi,Q9D_START,(uintptr_t)&services,sizeof services))
        if(!q9a_driver_call(&wifi,Q9D_PROBE,(uintptr_t)&source,sizeof source)) net_test(&wifi);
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
#if defined(Q9_UART_UPDATE) || defined(Q9_USB_SERIAL_ID)
    int transport=-1;
#ifdef Q9_USB_SERIAL_ID
    if(ready && q9_pi_usb_host()) {
        uint32_t start=q9_bcm_millis();
        while(q9_bcm_millis()-start<1500) zero_usb_poll();
        if(q9_pi_host_serial()>=0 && host_send("\nQ9 Pi Zero USB serial update window\n"))
            transport=UPDATE_HOST;
    }
#endif
#ifdef Q9_UART_UPDATE
    if(transport<0) {
        Q9X_KPrintf("\nQ9 Pi Zero UART update window\n");
        transport=UPDATE_UART;
    }
#endif
    /* Select a single request before users of /dd start. */
    uint32_t opened=q9_bcm_millis();
    const char *request="update\r";
    unsigned matched=0;
    while(transport>=0 && q9_bcm_millis()-opened<1500) {
        int c;
        if(transport==UPDATE_HOST) {
            unsigned char ch;
            zero_usb_poll();
            int n=q9a_driver_dispatch(NULL,Q9D_RX_READ,(uintptr_t)&ch,1);
            if(n<0) break;
            if(!n) continue;
            c=ch;
        } else c=zero_uart_read();
        if(c<0) continue;
#ifdef Q9_NETCHECK_SERIAL
        if(!matched && transport==UPDATE_HOST) {
            if(c=='t') request="term\r";
            if(c=='p') request="peer\r";
            if(c=='m') request="module\r";
        }
#endif
        if(c!=request[matched++]) break;
        if(!request[matched]) {
#ifdef Q9_NETCHECK_SERIAL
            if(request[0]!='u') receive_test_peer(request[0]);
            else
#endif
                update(transport);
            break;
        }
    }
#endif
    Q9X_IrqDisable();
    extern int q9_socket_path(struct q9_net_job *,void *);
    s=(struct arm_services){(uint32_t (*)(void *))Q9X_SvcFromSystem,zero_window_call,poll_console,zero_disk(),q9_socket_path};
    __asm__ volatile("mcr p15,0,%0,c13,c0,4"::"r"(&s):"memory");
}


/* Q$Open is available once IOMAN has registered its services. Transfer
 * the temporary file links to the instantiated driver and service. */
static int network_module(const char *path,const char *name,unsigned type,Q9X_ModDirEntry **entry)
{
    if(!Q9X_ModDirLink(&Q9X_g.moddir,name,type,entry)) return 0;
    return Q9X_LoadSystemFile(path,name,type,entry);
}
void zero_after_io(void)
{
    Q9X_ModDirEntry *driver=NULL,*protocol=NULL;
    if(Q9X_LoadSystemFile("/dd/MODULES/wifipi","wifipi",Q9X_MT_DRIVER,&driver) ||
       network_module("/dd/MODULES/netip","netip",Q9X_MT_SYSTEM,&protocol))
        Q9X_KPrintf("Network unavailable: check /dd/MODULES\n");
    else {
        Q9X_ModDirEntry *manager=NULL,*descriptor=NULL;
        if(network_module("/dd/MODULES/sockman","sockman",Q9X_MT_FILEMAN,&manager) ||
           network_module("/dd/MODULES/sock","sock",Q9X_MT_DESCRIPTOR,&descriptor))
            Q9X_KPrintf("Socket paths unavailable\n");
        probe_radio();
        Q9X_KPrintf("%s",radio_report);
    }
    if(protocol) (void)Q9X_ModDirUnlink(&Q9X_g.moddir,protocol);
    if(driver) (void)Q9X_ModDirUnlink(&Q9X_g.moddir,driver);
}
