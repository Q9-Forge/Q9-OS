/* Firmware mailbox framebuffer console, used before any OS or USB host exists. */
#include <stdint.h>
#include "framebuffer.h"
#define REG32(a) (*(volatile uint32_t *)(uintptr_t)(a))
static struct q9_framebuffer screen;
static unsigned char cells[(1024/8)*(768/16)];
#ifdef Q9A_DRIVER_MODULE
#include "drivers/native.h"
static struct q9a_driver_services services;
#define display_mailbox services.mailbox
#else
extern int q9_pi_mailbox(volatile uint32_t *);
#define display_mailbox q9_pi_mailbox
#endif
/* Keep scanout at zero. Mirroring bottom-row writes into the top row
 * exposes new text there when firmware scanout trails a pan request. */
static int allocate_screen(void)
{
    volatile uint32_t request[35] __attribute__((aligned(16)))={
        140,0,0x48003,8,8,1024,768,0x48004,8,8,1024,768,
        0x48005,4,4,32,0x48006,4,4,1,0x48009,8,8,0,0,
        0x40001,8,8,4096,0,0x40008,4,0,0,0};
    if(!display_mailbox(request) || !request[28] || !request[29] || !request[33]) return 0;
    uintptr_t address=request[28]&0x3fffffffU;
    unsigned int width=request[5],height=request[6],pitch=request[33]/4;
    unsigned int virtual_height=request[11];
    if(request[23] || request[24] || !address || width<640 || width>4096 || height<480 || height>2160 || pitch<width ||
        (request[33]&3) || request[15]!=32 || virtual_height<height ||
        (uint64_t)pitch*virtual_height*4>request[29]) return 0;
    /* Keep video memory outside the kernel arena: firmware allocations must
     * lie wholly inside the GPU reservation obtained before driver startup. */
    volatile uint32_t gpu[8] __attribute__((aligned(16)))={32,0,0x10006,8,0,0,0,0};
    if(!display_mailbox(gpu) || gpu[4]!=0x80000008 || address<gpu[5] ||
       (uint64_t)address+request[29]>(uint64_t)gpu[5]+gpu[6]) return 0;
    q9_fb_init(&screen,(volatile uint32_t *)address,width,height,pitch,virtual_height,0,0);
    /* Pi 400 HDMI scans RGB bytes even when a BGR request is echoed back.
     * Request RGB explicitly and convert WINMAN's 0x00RRGGBB at scanout. */
    screen.rgb_bytes=1;
    q9_fb_cache(&screen,cells,sizeof cells);
    return screen.pixels!=0;
}
void q9_pi_video_init(void)
{
    screen.pixels=0;
    volatile uint32_t power[8] __attribute__((aligned(16)))={32,0,0x28001,8,8,3,3,0};
    (void)display_mailbox(power);
    if(!allocate_screen()) return;
#if Q9A_PI_DEBUG
    const char *status="HDMI fixed viewport\r\n";
    while(*status) q9_fb_put(&screen,(unsigned char)*status++);
#endif
}
void q9_pi_video_put(unsigned char c)
{
    q9_fb_put(&screen,c);
}

#ifdef Q9A_DRIVER_MODULE
#include "../common/window_display.h"
int64_t q9a_driver_dispatch(void *data,uint64_t operation,uintptr_t a,uintptr_t b)
{
    (void)data;(void)b;
    switch(operation) {
    case Q9D_START:
        if(!a || ((const struct q9a_driver_services *)a)->abi!=Q9A_DRIVER_ABI) return -1;
        services=*(const struct q9a_driver_services *)a;
        if(!services.mailbox) return -1;
        q9_pi_video_init();return screen.pixels?0:-1;
    case Q9D_GRID:
        if (!grid_cols && screen.pixels) q9_fb_cursor(&screen,0);
        return grid(a);
    case Q9D_VIEWPORT: return (cell_height << 16) | cell_width;
    case Q9D_POINTER: return b==sizeof(struct wm_pointer)?set_pointer((void *)a):-1;
    case Q9D_RASTER: return b==sizeof(struct wm_raster)?raster((void *)a):-1;
    case Q9D_BLIT: return b==sizeof(struct wm_span)?blit((void *)a):-1;
    case Q9D_WRITE: q9_pi_video_put((unsigned char)a);return 0;
    case Q9D_STOP: erase_pointer();q9_fb_cursor(&screen,0);return 0;
    default:return -1;
    }
}
#endif
