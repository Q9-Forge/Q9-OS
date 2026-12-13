/* BCM2711 HDMI0. Firmware owns the display timing. Only touch the MAI,
 * audio packet and clock recovery fields after confirming HDMI packet mode.
 * Register references: Broadcom BCM2711 peripherals, Linux vc4_hdmi_regs.h
 * and Circle's Pi 4 HDMI sound driver. No audio interrupt is required. */
#include "../../../manager/sound/audio.h"
#include "pi400/native/memory_layout.h"
#define REG(addr) (*(volatile uint32_t *)(uintptr_t)(addr))
#define HDMI(offset) REG(0xfef00700u + (offset))
#define MAI(offset) REG(0xfef20000u + (offset))
#define PACKET(offset) REG(0xfef01b00u + (offset))
#define DMA(offset) REG(dma + (offset))
#define BUS(a) ((uint32_t)(uintptr_t)(a) | 0xc0000000u)
#define PERIODS 8u
struct dma_cb {
    uint32_t info, source, target, length, stride, next, pad[2];
};
struct ring {
    struct dma_cb cb[PERIODS];
    uint32_t data[PERIODS][2 * AUDIO_FRAMES];
};
_Static_assert(sizeof(struct ring) <= Q9_PI_AUDIO_BYTES, "audio pool");
_Static_assert(Q9_PI_AUDIO_POOL + Q9_PI_AUDIO_BYTES <= Q9_PI_SHARED_BASE + Q9_PI_SHARED_SIZE,
               "DMA range");
_Static_assert(PERIODS *AUDIO_FRAMES % 192 == 0, "IEC 60958 blocks");
static volatile struct ring *const ring = (void *)(uintptr_t)Q9_PI_AUDIO_POOL;
static uint32_t dma, last, queued;
static uint64_t deadline, frequency, last_poll;
static struct q9a_driver_services services;
static int running;
static uint64_t counter(void)
{
    uint64_t t;
    __asm__ volatile("mrs %0,cntpct_el0" : "=r"(t));
    return t;
}
static void barrier(void) { __asm__ volatile("dsb sy" ::: "memory"); }
static void fill(unsigned index, const struct audio_block *src)
{
    /* Consumer PCM, 48 kHz, 24-bit slots. B marks the start of every 192 frames. */
    const uint64_t status = UINT64_C(0xdb02000004);
    for (unsigned i = 0; i < AUDIO_FRAMES; i++) {
        unsigned frame = (index * AUDIO_FRAMES + i) % 192;
        uint32_t flags = frame == 0 ? 15 : 0;
        if (frame < 40 && ((status >> frame) & 1))
            flags |= 1u << 30;
        for (unsigned c = 0; c < 2; c++) {
            uint32_t word = flags;
            if (src)
                word |= (uint32_t)(uint16_t)src->samples[i][c] << 12;
            word |= (uint32_t)__builtin_parity(word) << 31;
            ring->data[index][2 * i + c] = word;
        }
    }
    barrier();
}
static int stop(void)
{
    if (!running)
        return 0;
    DMA(0) = 1u << 31;
    barrier();
    for (unsigned retry = 0; retry < 100000; retry++) {
        if (!(DMA(0) & ((1u << 31) | 1u))) {
            running = 0;
            MAI(0x10) = 0x206;
            HDMI(0xbc) &= ~16u;
            barrier();
            return 0;
        }
    }
    return -205;
}
static int init(const struct q9a_driver_services *svc)
{
    if (!svc || !svc->mailbox || !(HDMI(0xbc) & 0x10000))
        return -205;
    volatile uint32_t channels[7] __attribute__((aligned(16))) = {28, 0, 0x60001, 4, 0, 0, 0};
    volatile uint32_t pixel[8] __attribute__((aligned(16))) = {32, 0, 0x30002, 8, 4, 14, 0, 0};
    if (!svc->mailbox(channels) || channels[4] != 0x80000004 || !svc->mailbox(pixel) ||
        pixel[4] != 0x80000008 || pixel[6] < 10000000 || pixel[6] > 340000000)
        return -205;
    unsigned ch;
    for (ch = 7; ch <= 10; ch++)
        if ((channels[5] & (1u << ch)) && (REG(0xfe007ff0) & (1u << ch)) &&
            !(REG(0xfe007000 + ch * 256) & 1))
            break;
    if (ch > 10)
        return -205;
    dma = 0xfe007000 + ch * 256;
    __asm__ volatile("mrs %0,cntfrq_el0" : "=r"(frequency));
    DMA(0) = 1u << 31;
    barrier();
    for (unsigned t = 0; DMA(0) & (1u << 31); t++)
        if (t == 100000)
            return -205;
    DMA(0x20) = 7;
    for (unsigned i = 0; i < PERIODS; i++) {
        volatile struct dma_cb *cb = ring->cb + i;
        cb->info = (1u << 26) | (10u << 16) | (1u << 8) | (1u << 6) | (1u << 3);
        cb->source = BUS(ring->data[i]);
        cb->target = 0x7ef2001c;
        cb->length = sizeof ring->data[i];
        cb->stride = 0;
        cb->next = BUS(&ring->cb[(i + 1) % PERIODS]);
        cb->pad[0] = cb->pad[1] = 0;
        fill(i, 0);
    }
    HDMI(0xbc) &= ~16u;
    uint64_t until = counter() + frequency / 20;
    while (HDMI(0xc4) & 16u)
        if (counter() > until)
            return -205;
    MAI(0x10) = 0x8207;
    MAI(0x20) = 2250u << 8; /* 108 MHz / 48000 */
    MAI(0x18) = (2u << 16) | (9u << 8);
    MAI(0x14) = 0x10101010;
    HDMI(0xa0) = 0x0c000003;
    HDMI(0x9c) = 0x10;
    HDMI(0xb8) = (1u << 29) | (1u << 24) | (15u << 10) | 3;
    HDMI(0xc8) = (1u << 24) | 6144;
    HDMI(0xcc) = pixel[6] / 1000;
    HDMI(0xd0) = pixel[6] / 1000;
    PACKET(0x90) = 0x0a0184;
    PACKET(0x94) = 0x170;
    for (unsigned j = 0x98; j <= 0xb0; j += 4)
        PACKET(j) = 0;
    HDMI(0xbc) |= 16;
    REG(0xfef00f04) &= ~16u;
    last = queued = 0;
    last_poll = counter();
    deadline = last_poll + frequency / 4;
    DMA(4) = BUS(&ring->cb[0]);
    barrier();
    DMA(0) = (1u << 28) | (8u << 20) | (8u << 16) | 1;
    MAI(0x10) = 0x3028;
    barrier();
    running = 1;
    return 0;
}
static int space(void)
{
    if (!running)
        return -205;
    uint32_t off = DMA(4) - BUS(&ring->cb[0]);
    if ((DMA(0) & 0x100) || off >= sizeof ring->cb || off % 32) {
        stop();
        return -205;
    }
    unsigned now = off / 32;
    uint64_t tick = counter();
    /* The DMA cursor wraps every 80 ms. A long synchronous SD operation
     * can hide one or more revolutions. Only diagnose a stuck cursor when
     * we have actually monitored it continuously. */
    if (tick - last_poll >= frequency * PERIODS / 100) {
        for (unsigned i = 1; i < PERIODS; i++)
            fill((now + i) % PERIODS, 0);
        last = now;
        queued = 0;
        deadline = tick + frequency / 4;
    }
    last_poll = tick;
    if (now != last)
        deadline = tick + frequency / 4;
    else if (tick > deadline) {
        stop();
        return -205;
    }
    while (last != now) {
        fill(last, 0);
        last = (last + 1) % PERIODS;
        if (queued)
            queued--;
    }
    return queued < 4;
}
int64_t q9a_driver_dispatch(void *ctx, uint64_t op, uintptr_t a, uintptr_t b)
{
    (void)ctx;
    if (op == AUDIO_GET && (a == Q9A_SS_SND_OUTPUTS || a == Q9A_SS_SND_OUTPUT))
        return Q9A_SND_HDMI;
    if (op == AUDIO_GET && a == Q9A_SS_SND_CONNECTED)
        return running ? Q9A_SND_HDMI : 0;
    if (op == AUDIO_SET && a == Q9A_SS_SND_OUTPUT)
        return !b || b == Q9A_SND_HDMI ? 0 : -246;
    if (op == Q9D_TX_FLUSH)
        return queued;
    if (op == Q9D_START && a) {
        services = *(const struct q9a_driver_services *)a;
        return init(&services);
    }
    if (op == Q9D_CONTROL && !running)
        return init(&services);
    if (op == Q9D_STOP)
        return stop();
    if (op == Q9D_TX_SPACE || op == Q9D_POLL)
        return space();
    if (op == Q9D_TX_WRITE && running && b == sizeof(struct audio_block) && a && queued < 4) {
        fill((last + 2 + queued) % PERIODS, (void *)a);
        queued++;
        return 0;
    }
    return -208;
}
