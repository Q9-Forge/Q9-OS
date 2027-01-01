/* Firmware framebuffer for the native SCF window console. COM1 mirrors /term. */
#include "pc_video.h"
#include "q9char.h"
#include "../../video/winman/defaults.h"
static struct {
    volatile uint32_t *pixels;
    unsigned width, height, pitch, rgb_bytes;
} screen;
#include "../../video/common/window_display.h"
#include "../../video/common/font8x8_basic.h"
#define Q9_UART_POLL_ONLY
#include "port/uart_bus.h"
#include "../sc16550/uart.h"

int64_t q9a_driver_dispatch(void *data,uint64_t op,uintptr_t a,uintptr_t b)
{
    (void)data;
    struct uart_port port={.port=0x3f8};
    switch(op) {
    case Q9D_START: {
        const struct pc_video *v=PC_X64_VIDEO;
        if(v->magic==PC_VIDEO_MAGIC && pc_video_valid(v)) {
            screen.pixels=(volatile uint32_t *)(uintptr_t)v->base;
            screen.width=v->width;
            screen.height=v->height;
            screen.pitch=v->pitch/4;
        }
        return 0;
    }
    case Q9D_READ: {
        unsigned status = reg_read(&port, UART_LSR);
        if (!(status & LSR_DR)) return -1;
        int byte = reg_read(&port, UART_DATA);
        /* A physical serial BREAK returns maintenance input to /w1. */
        return (status & LSR_BREAK) ? WM_FIRST : byte;
    }
    case Q9D_WRITE: uart_transmit(&port,a,UART_TX_LIMIT);return 0;
    case Q9D_STOP: return 0;
    default:
        if(screen.pixels) return wm_display_op(op,a,b);
        /* Serial-only Multiboot and machines without a usable framebuffer. */
        if(op==Q9D_GRID) return (24<<16)|(a==40?40:80);
        if(op==Q9D_VIEWPORT) return (16<<16)|8;
        if(op==Q9D_DISPLAY_INFO) return -208;
        return 0;
    }
}
