#include "q9scfdrv.h"
extern uint32_t q9null_init(void *,Q9_DevList *),q9null_term(void *,Q9_DevList *);
extern int32_t q9null_read(void *,Q9_DevList *),q9null_ready(void *,Q9_DevList *);
extern uint32_t q9null_write(void *,Q9_DevList *,uint8_t);
uint32_t mod_entry(Q9_ScfDrvDispatch *s)
{ s->magic=Q9_SCFDRV_MAGIC;s->init=q9null_init;s->term=q9null_term;s->read_byte=q9null_read;s->write_byte=q9null_write;s->ready_count=q9null_ready;return 0; }
