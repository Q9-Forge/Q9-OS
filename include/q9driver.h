/* Native-width driver contract. Each target supplies its own module entry
 * convention. All nested operations carry the instance pointer explicitly. */
#ifndef Q9A_NATIVE_DRIVER_H
#define Q9A_NATIVE_DRIVER_H
#include <stdint.h>
#include <stddef.h>
#define Q9A_DRIVER_ABI 1U
#define Q9A_DRIVER_MAGIC UINT64_C(0x3156524439413951)
/* IOMan starts local drivers with a=services and b=descriptor port. */
enum q9a_driver_operation {
    Q9D_START, Q9D_READ, Q9D_WRITE, Q9D_POLL, Q9D_STOP,
    Q9D_CONNECTED, Q9D_RX_COUNT, Q9D_RX_READ, Q9D_TX_SPACE, Q9D_TX_WRITE,
    Q9D_TX_FLUSH, Q9D_RX_CLEAR, Q9D_QUIET, Q9D_STATUS, Q9D_RECONNECT,
    Q9D_PROBE, Q9D_BLOCK_READ, Q9D_BLOCK_WRITE, Q9D_BLOCK_INFO, Q9D_BLOCK_SYNC,
    Q9D_FILE_JOB, Q9D_CONTROL, Q9D_GRID, Q9D_BLIT, Q9D_RASTER, Q9D_WRITE_SPAN,
    Q9D_MOUSE, Q9D_VIEWPORT, Q9D_POINTER, Q9D_GP_LIST, Q9D_WINDOW_DEFAULTS, Q9D_SESSION, Q9D_WINDOW_END, Q9D_GP_GROUP, Q9D_CANVAS_MOUSE,
    Q9D_WRITE_RECORD, Q9D_NET_MTU,
    /* Optional receive burst hint in full frames. Nonpositive means unspecified. */
    Q9D_NET_RX_BURST, Q9D_MILLIS, Q9D_BLOCK_REPORT,
    /* Keyboard layout: SET a=struct q9_keymap (0 restores US), b=size;
     * GET a=name buffer, b=Q9_KEYMAP_NAME. */
    Q9D_KEYMAP_SET, Q9D_KEYMAP_GET,
    Q9D_CANVAS_SIZE,
    /* The two slots between belong to q9a_backdrop_operation. */
    Q9D_DISPLAY_INFO = Q9D_CANVAS_SIZE + 3,
    Q9D_BT_USB_TRANSPORT = 0x100
};
struct q9a_session {
    const char *program;
    uint32_t pid, volume, signal;
    uint64_t generation;
};
/* The slot after Q9D_KEYMAP_GET belongs to the indexed canvas. */
enum q9a_backdrop_operation {
    Q9D_BACKDROP = Q9D_KEYMAP_GET + 2, Q9D_WINDOW_BACKDROP
};
struct q9a_window_defaults {
    uint8_t type,x,y,width,height,fg,bg,border;
    uint16_t font,pointer;
};
struct q9a_output_span { const unsigned char *bytes; unsigned int count; };
struct q9a_block_read { uint64_t sector; void *buffer; };
struct q9a_block_info { uint64_t sectors; uint32_t sector_size,read_only; };
struct q9a_usb_status {
    uint32_t initialized,mounted,connected,resets,enumerations,descriptors;
    uint32_t gotgctl,gintsts,gintmsk,gusbcfg,gahbcfg,dctl,dsts,pcgcctl;
    uint32_t gsnpsid,ghwcfg2,ghwcfg4;
    uint32_t rx_events,last_rx,setup_events,outctl,outsize,outint,dcfg;
    uint32_t setup0,setup1,inctl,txfifo,rxfifo,ghwcfg3;
};
typedef int64_t (*q9a_driver_entry)(void *,uint64_t,uintptr_t,uintptr_t);
struct q9a_driver_instance { void *data; q9a_driver_entry entry; };
struct q9a_console_devices {
    uint64_t magic;
    struct q9a_driver_instance output,input,mirror;
    void *(*allocate)(size_t);
    void (*release)(void *, size_t);
};
/* Optional WINMAN start policy. Existing callers pass just the device table. */
struct wm_start {
    struct q9a_console_devices devices;
    unsigned keyboard_only, attach_on_open, preserve_primary;
};
struct q9a_native_allocation {
    struct q9a_driver_instance instance;
    void *allocation;
    size_t size;
};
#define Q9A_CONSOLE_DEVICES_MAGIC UINT64_C(0x5139434f4e533031)
struct q9a_driver_services {
    uint64_t abi;
    int (*mailbox)(volatile uint32_t *);
    void (*diagnostic)(unsigned char);
    /* Zeroed system memory for drivers that own large buffers. May be null. */
    void *(*allocate)(size_t);
};
struct q9a_control_config {
    const void *boot_context;
    struct q9a_console_devices console;
    void *context;
    int (*quiesce)(void *);
    struct q9a_driver_instance self;
    void *module_context;
    int (*acquire)(void *,const char *,unsigned,uint64_t,struct q9a_driver_instance *);
};
static inline int64_t q9a_driver_call(const struct q9a_driver_instance *d,uint64_t op,uintptr_t a,uintptr_t b)
{ return d->entry?d->entry(d->data,op,a,b):-1; }
#endif
