/* UART0 byte driver. Line editing and Q9 path semantics stay in existing SCF. */
#include "q9scfdrv_x86.h"
#define REG(a) (*(volatile uint32_t *)(uintptr_t)(a))
static uint32_t init(void *s,Q9_DevList *d) { (void)s;return (uintptr_t)d->port==0x3ff40000U?0:0xe1; }
static uint32_t term(void *s,Q9_DevList *d) { (void)s;(void)d;return 0; }
static int32_t ready(void *s,Q9_DevList *d) { (void)s;return REG((uintptr_t)d->port+0x1c)&255; }
static int32_t read_byte(void *s,Q9_DevList *d) { return ready(s,d)?(int32_t)(REG((uintptr_t)d->port)&255):Q9_SCFDRV_AGAIN; }
static uint32_t write_byte(void *s,Q9_DevList *d,uint8_t c)
{ (void)s;while(((REG((uintptr_t)d->port+0x1c)>>16)&255)>=126){} REG((uintptr_t)d->port)=c;return 0; }
uint32_t mod_entry(Q9_ScfDrvDispatch *s)
{ s->magic=Q9_SCFDRV_MAGIC;s->init=init;s->term=term;s->read_byte=read_byte;s->write_byte=write_byte;s->ready_count=ready;return 0; }
