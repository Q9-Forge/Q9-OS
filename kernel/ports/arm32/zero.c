#include "../../core/boot_output.h"
#include "memory.h"
#include "../../../driver/system/bcm/watchdog.h"
/* BCM2835, original Raspberry Pi Zero. All addresses are ARM physical. */
#include "q9_port.h"
#include "q9k_fmt.h"
#include "q9k_boot.h"
#include "q9k_sysglob.h"
#include "q9k_task.h"
#include "bcm_board.h"
#include "usb_power.h"
#include "broadcom/defines.h"
#include "broadcom/interrupts.h"
extern void zero_monitor(void) __attribute__((noreturn));
extern void zero_mirror(unsigned char);

#define REG(off) (*(volatile uint32_t *)(0x20000000U + (off)))
#define UART(off) REG(0x201000 + (off))
#define TIMER(off) REG(0x3000 + (off))
#define IRQ(off) REG(0xb200 + (off))
static uint32_t period;

/* Single-core ARM1176 identity map. The kernel and its arena use write-back
 * memory. Staging, firmware requests and GPU scanout bypass the CPU caches.
 * MMIO is Device memory. Nothing above the BCM2835 peripheral aperture is mapped. */
static void identity_map(void)
{
    enum {
        SECTION = 2,
        PRIV_RW = 1 << 10,
        XN = 1 << 4,
        SHARED = 1 << 16,
        NORMAL_NC = 1 << 12,
        WRITE_BACK = 12,
        DEVICE = 4
    };
    uint32_t *table = (void *)ZERO_TABLE;
    for (unsigned i = 0; i < 4096; i++) {
        uint32_t address = i << 20;
        uint32_t attrs = address < Q9_UPDATE_STAGE ? WRITE_BACK
                         : address < 0x04000000    ? NORMAL_NC
                         : address < 0x20000000    ? NORMAL_NC | XN
                                                   : DEVICE | SHARED | XN;
        table[i] = i < 0x210 ? address | attrs | SECTION | (address == ZERO_BOOT_BASE ? 2U<<10 :
                  (i && address < Q9_UPDATE_STAGE) ? 3U<<10 : PRIV_RW) : 0;
    }
    uint32_t control;
    __asm__ volatile("mcr p15,0,%1,c7,c10,4\n"
                     "mcr p15,0,%1,c7,c6,0\n" /* invalidate D-cache before first use */
                     "mcr p15,0,%1,c7,c5,0\n"
                     "mcr p15,0,%1,c7,c5,6\n"
                     "mcr p15,0,%1,c2,c0,2\n" /* TTBCR.N = 0 */
                     "mcr p15,0,%2,c2,c0,0\n"
                     "mcr p15,0,%3,c3,c0,0\n" /* domain 0 client */
                     "mcr p15,0,%1,c8,c7,0\n"
                     "mcr p15,0,%1,c7,c10,4\n"
                     "mrc p15,0,%0,c1,c0,0"
                     : "=r"(control)
                     : "r"(0), "r"(table), "r"(1)
                     : "memory");
    control |= (1U << 23) | (1U << 12) | (1U << 11) | 5U; /* XP, I, Z, C, M */
    __asm__ volatile("mcr p15,0,%0,c1,c0,0\n mcr p15,0,%1,c7,c5,4" ::"r"(control), "r"(0)
                     : "memory");
}

int zero_system_boot;
void zero_boot(unsigned size, unsigned system)
{
    extern void Q9X_KernelMain(uint32_t, uint32_t);
    static struct q9x_boot_handoff boot;
    identity_map();
    zero_system_boot = system;
    boot.ranges[0] = (struct q9x_boot_range){ZERO_BOOT_BASE, size};
    boot.range_count = 1;
    /* Reserve the last MiB of our 64 MiB window for RAM updates. */
    q9_boot_memory_init(&boot.memory);
    q9_boot_memory_add(&boot.memory, 0, 0x200000, 0, Q9_UPDATE_STAGE - 0x200000,
                       Q9_BOOT_RAM_BYTE | Q9_BOOT_RAM_EXEC, Q9_BOOT_RAM_FREE);
    Q9X_KernelMain(Q9X_LOADER_MAGIC, (uintptr_t)&boot);
}

void Q9X_ConsoleInit(void)
{
    /* GPIO14/15 ALT0, PL011 at 115200 with init_uart_clock=48000000. */
    REG(0x200004) = (REG(0x200004) & ~(63U << 12)) | (36U << 12);
    UART(0x30) = 0;
    UART(0x44) = 0x7ff;
    UART(0x24) = 26;
    UART(0x28) = 3;
    UART(0x2c) = 0x70;
    UART(0x30) = 0x301;
}
void zero_uart_write(unsigned char c)
{
    while (UART(0x18) & 32U) {
    }
    UART(0) = c;
}
static void put(void *unused, char ch)
{
    (void)unused;
    if (ch == '\n') put(0, '\r');
    zero_mirror((uint8_t)ch);
}
void Q9X_ConsoleWrite(const char *text, uint32_t n)
{
    while (n--)
        put(0, *text++);
}
void Q9X_KPrintf(const char *fmt, ...)
{
    uint32_t flags = Q9X_IrqSave();
    va_list ap;
    va_start(ap, fmt);
    Q9X_VFormat(put, 0, fmt, ap);
    va_end(ap);
    Q9X_IrqRestore(flags);
}
void Q9X_PlatformBanner(void)
{
    Q9X_KPrintf("Q9-OS/ARM32 Raspberry Pi Zero\n");
}
int zero_uart_read(void)
{
    return (UART(0x18) & 16U) ? -1 : (int)(UART(0) & 255U);
}

/* Use a permanent uncached buffer so a late firmware response cannot
 * overwrite a returned stack frame. The boot image lives in low RAM. */
static unsigned usb_failure = ZERO_USB_INIT;
unsigned zero_usb_failure(void)
{
    return usb_failure;
}

static unsigned property_request(volatile uint32_t *request, uint32_t alias)
{
    uint32_t token = alias | (uintptr_t)request | 8U;
    uint32_t start = TIMER(4);
    while (REG(0xb8b8) & 0x80000000U)
        if (TIMER(4) - start > 500000) return ZERO_USB_SEND;
    q9_bcm_barrier();
    REG(0xb8a0) = token;
    q9_bcm_barrier();
    unsigned result = ZERO_USB_REPLY;
    start = TIMER(4);
    while (TIMER(4) - start < 1000000) {
        if (REG(0xb898) & 0x40000000U) continue;
        uint32_t reply = REG(0xb880);
        q9_bcm_barrier();
        if (zero_mailbox_match(reply, token)) return ZERO_USB_OK;
        result = ZERO_USB_UNMATCHED;
    }
    /* A valid response in this unique buffer also confirms completion
     * if the mailbox notification was lost. Never accept a request echo. */
    q9_bcm_barrier();
    return request[1] ? ZERO_USB_OK : result;
}

static unsigned property(volatile uint32_t *message)
{
    /* BCM2835 GPU bus aliases. Keep each buffer alive for late replies. */
    static const uint32_t aliases[] = {0xc0000000U, 0x40000000U};
    volatile uint32_t (*requests)[36] = (void *)ZERO_MAILBOX_AREA;
    unsigned words = message[0] / 4;
    if (words < 4 || words > 36 || message[0] % 4) return ZERO_USB_TAG;
    unsigned failure = ZERO_USB_REPLY;
    for (unsigned i = 0; i < 2; i++) {
        volatile uint32_t *request = requests[i];
        for (unsigned j = 0; j < words; j++)
            request[j] = message[j];
        unsigned result = property_request(request, aliases[i]);
        if (result == ZERO_USB_REPLY || result == ZERO_USB_UNMATCHED) {
            if (result == ZERO_USB_UNMATCHED) failure = result;
            continue;
        }
        if (result) return result;
        for (unsigned j = 0; j < words; j++)
            message[j] = request[j];
        return message[1] == 0x80000000U ? ZERO_USB_OK : ZERO_USB_TAG;
    }
    return failure;
}

int zero_property(volatile uint32_t *message)
{
    unsigned error = property(message);
    if (Q9_BOOT_DEBUG && message[2] == 0x48003)
        Q9X_KPrintf("HDMI response %u %ux%u buffer %08x pitch %u\n", error, message[5], message[6],
                    message[28], message[33]);
    return !error;
}

int zero_mailbox(volatile uint32_t *message)
{
    usb_failure = property(message);
    if (!usb_failure) usb_failure = zero_usb_reply(message);
    if (Q9_BOOT_DEBUG) Q9X_KPrintf("USB power response %08x tag %08x id %u state %u\n", message[1], message[4],
                message[5], message[6]);
    if (usb_failure) return 0;
    uint32_t id = *(volatile uint32_t *)(USB_OTG_GLOBAL_BASE + 0x40);
    if (Q9_BOOT_DEBUG) Q9X_KPrintf("USB core %08x\n", id);
    if ((id >> 16) != 0x4f54) {
        usb_failure = ZERO_USB_CORE;
        return 0;
    }
    usb_failure = ZERO_USB_INIT;
    return 1;
}

void zero_act(unsigned high)
{
    REG(high ? 0x200020 : 0x20002c) = 1U << (47 - 32);
}

void zero_test_passed(void)
{
    Q9X_KPrintf("ARM32 kernel test PASS\n");
    REG(0x200010) = (REG(0x200010) & ~(7U << 21)) | (1U << 21);
    zero_act(0);
    zero_monitor();
}

void Q9X_Shutdown(int failed)
{
    Q9X_IrqDisable();
    Q9X_KPrintf("ARM32 stopped (%u)\n", (unsigned)failed);
    REG(0x200010) = (REG(0x200010) & ~(7U << 21)) | (1U << 21);
    for (;;) {
        zero_act((TIMER(4) >> 19) & 1U);
    }
}
uint32_t Q9X_PlatformReset(void)
{
    Q9X_IrqDisable();
    q9_bcm_watchdog(0x20000000U, 32);
    q9_bcm_barrier();
    for (;;) {
    }
}
/* USB and timer share the ARM IRQ vector. A USB-only interrupt must
 * not advance the scheduler or move the next timer deadline. */
static volatile unsigned usb_irqs;
volatile unsigned zero_usb_poll_only;
static unsigned storm_status;
#define USB_REG(off) (*(volatile uint32_t *)(USB_OTG_GLOBAL_BASE + (off)))
int zero_usb_interrupt(void)
{
    if (!(IRQ(4) & (1U << USB_IRQn))) return 0;
    extern void tusb_int_handler(uint8_t, _Bool);
    /* The TinyUSB host enables OTGINT but only handles host transfers.
     * Acknowledge latched OTG changes at their source (GOTGINT, W1C). */
    if (USB_REG(0x14) & 4U) USB_REG(0x04) = USB_REG(0x04);
    static uint32_t start, burst;
    uint32_t now = TIMER(4);
    if (now - start >= 1000) {
        start = now;
        burst = 0;
    }
    if (++burst > 128) {
        storm_status = USB_REG(0x14) & USB_REG(0x18);
        zero_usb_poll_only = 1;
        BP_DisableIRQ(USB_IRQn);
    } else {
        tusb_int_handler(0, 1);
        ++usb_irqs;
    }
    __asm__ volatile("mcr p15,0,%0,c7,c10,4" :: "r"(0) : "memory");
    return !(IRQ(4) & 2U);
}
void zero_usb_report(void)
{
    if (zero_usb_poll_only) Q9X_KPrintf("USB polling fallback %08x\n",storm_status);
    if (Q9_BOOT_DEBUG) Q9X_KPrintf("USB host port %08x interrupts %u\n",
                *(volatile uint32_t *)(USB_OTG_GLOBAL_BASE + 0x440), usb_irqs);
}
void Q9X_PicInit(void)
{
    IRQ(0x1c) = IRQ(0x20) = IRQ(0x24) = 0xffffffff;
}
void Q9X_PitInit(uint32_t hz)
{
    period = 1000000U / hz;
    TIMER(0) = 2;
    TIMER(0x10) = TIMER(4) + period;
}
void Q9X_PicUnmask(uint8_t irq)
{
    if (irq) Q9X_Panic("unknown interrupt", 0);
    IRQ(0x10) = 2;
}
void Q9X_PicEoi(uint8_t irq)
{
    (void)irq;
    TIMER(0) = 2;
    TIMER(0x10) = TIMER(4) + period;
}
