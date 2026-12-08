#include "q9scfdrv_x86.h"
extern uint32_t q9nullx_init(void *,Q9_DevList *),q9nullx_term(void *,Q9_DevList *);
extern int32_t q9nullx_read(void *,Q9_DevList *),q9nullx_ready(void *,Q9_DevList *);
extern uint32_t q9nullx_write(void *,Q9_DevList *,uint8_t);
uint32_t mod_entry(Q9_ScfDrvDispatch *s)
{ s->magic=Q9_SCFDRV_MAGIC;s->init=q9nullx_init;s->term=q9nullx_term;s->read_byte=q9nullx_read;s->write_byte=q9nullx_write;s->ready_count=q9nullx_ready;return 0; }
