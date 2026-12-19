#pragma once
#include <stdint.h>

/* Caller-owned state. Feed arbitrary chunks, then flush to a WinMan path.
 * Replies and encoded keyboard input share one ordered transport queue. */
enum { VT_COLS=128, VT_ROWS=48 };
struct vt_cell { uint8_t ch,fg,bg,style; };
struct vt_cursor { unsigned x,y; struct vt_cell pen; };
struct vt_page {
    struct vt_cell cells[VT_ROWS][VT_COLS];
    struct vt_cursor cur,saved;
    unsigned top,bottom,wrap;
};
struct vt {
    struct vt_page pages[2];
    unsigned cols,rows,alt,visible,autowrap,origin,insert,application;
    unsigned state,private_mode,params[20],index,invalid,charset,graphic,shift;
    unsigned utf_left,utf_value,last,key_state;
    uint8_t left[VT_ROWS],right[VT_ROWS],queue[256];
    unsigned queued,changed;
};
typedef int (*vt_write_fn)(void *,const uint8_t *,unsigned);
void vt_init(struct vt *,unsigned,unsigned);
void vt_resize(struct vt *,unsigned,unsigned);
void vt_feed(struct vt *,const uint8_t *,unsigned);
int vt_flush(struct vt *,vt_write_fn,void *);
int vt_finish(struct vt *,vt_write_fn,void *);
void vt_key(struct vt *,uint8_t);
void vt_key_timeout(struct vt *);
