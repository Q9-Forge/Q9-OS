#include "vt.h"
#include <string.h>

enum { BOLD=1, UNDER=2, INVERSE=4 };
enum { TEXT, ESC, CSI, STRING, STRING_ESC, CHARSET, IGNORE };
static unsigned minval(unsigned a,unsigned b) { return a<b?a:b; }
static unsigned bound(unsigned x,unsigned lo,unsigned hi) { return x<lo?lo:minval(x,hi); }
static struct vt_page *page(struct vt *v) { return &v->pages[v->alt]; }
static struct vt_cell normal(void) { return (struct vt_cell){' ',7,0,0}; }
static void dirty(struct vt *v,unsigned y,unsigned a,unsigned b)
{
    if(a<v->left[y]) v->left[y]=a;
    if(b>v->right[y]) v->right[y]=b;
    v->changed=1;
}
static void repaint(struct vt *v)
{
    for(unsigned y=0;y<v->rows;y++) dirty(v,y,0,v->cols);
}
static void erase(struct vt *v,unsigned y,unsigned a,unsigned b)
{
    struct vt_page *p=page(v);
    struct vt_cell blank=p->cur.pen;
    blank.ch=' ';
    for(unsigned x=a;x<b;x++) p->cells[y][x]=blank;
    dirty(v,y,a,b);
}
static void reset_page(struct vt *v)
{
    struct vt_page *p=page(v);
    p->cur=(struct vt_cursor){0,0,normal()};
    p->saved=p->cur;
    p->top=p->wrap=0;p->bottom=v->rows-1;
    for(unsigned y=0;y<v->rows;y++) erase(v,y,0,v->cols);
}
void vt_resize(struct vt *v,unsigned w,unsigned h)
{
    w=bound(w,1,VT_COLS);h=bound(h,1,VT_ROWS);
    for(unsigned i=0;i<2;i++) {
        struct vt_page *p=&v->pages[i];
        for(unsigned y=0;y<h;y++)
            for(unsigned x=y>=v->rows?0:v->cols;x<w;x++) p->cells[y][x]=normal();
        p->cur.x=minval(p->cur.x,w-1);p->cur.y=minval(p->cur.y,h-1);
        p->saved.x=minval(p->saved.x,w-1);p->saved.y=minval(p->saved.y,h-1);
        p->top=p->wrap=0;p->bottom=h-1;
    }
    v->cols=w;v->rows=h;
    memset(v->right,0,sizeof v->right);
    repaint(v);
}
void vt_init(struct vt *v,unsigned w,unsigned h)
{
    memset(v,0,sizeof *v);
    v->autowrap=v->visible=1;
    vt_resize(v,w,h);
    v->alt=1;reset_page(v);v->alt=0;reset_page(v);
}
static void scroll(struct vt *v,unsigned top,unsigned bottom,unsigned n,int down)
{
    struct vt_page *p=page(v);
    unsigned count=bottom-top+1;
    n=minval(n,count);
    for(unsigned i=0;i<count;i++) {
        unsigned y=down?bottom-i:top+i;
        if(i+n<count) {
            memcpy(p->cells[y],p->cells[down?y-n:y+n],v->cols*sizeof(struct vt_cell));
            dirty(v,y,0,v->cols);
        } else erase(v,y,0,v->cols);
    }
}
static void line(struct vt *v,int reverse)
{
    struct vt_page *p=page(v);
    p->wrap=0;
    if(p->cur.y==(reverse?p->top:p->bottom)) scroll(v,p->top,p->bottom,1,reverse);
    else if(reverse) { if(p->cur.y) p->cur.y--; }
    else if(p->cur.y+1<v->rows) p->cur.y++;
}
static void shift_cells(struct vt *v,unsigned n,int insert)
{
    struct vt_cursor *c=&page(v)->cur;
    struct vt_cell *a=page(v)->cells[c->y]+c->x;
    unsigned count=v->cols-c->x;
    n=minval(n,count);
    for(unsigned i=0;i<count-n;i++) {
        unsigned at=insert?count-1-i:i;
        a[at]=a[insert?at-n:at+n];
    }
    unsigned x=insert?c->x:v->cols-n;
    erase(v,c->y,x,x+n);dirty(v,c->y,c->x,v->cols);
}
static void glyph(struct vt *v,unsigned ch)
{
    struct vt_page *p=page(v);
    struct vt_cursor *c=&p->cur;
    if(p->wrap && v->autowrap) { c->x=0;line(v,0); }
    if(v->insert) shift_cells(v,1,1);
    v->last=ch;
    struct vt_cell cell=c->pen;cell.ch=ch;
    p->cells[c->y][c->x]=cell;
    dirty(v,c->y,c->x,c->x+1);
    if(c->x+1<v->cols) c->x++;
    else p->wrap=v->autowrap;
}
static unsigned rgb(unsigned r,unsigned g,unsigned b)
{
    /* Default WinMan RGB palette, indexed in ANSI order. */
    static const unsigned colors[]={0,0xc03030,0x20b040,0xc09030,0x2040b0,0xb040b0,0x20b0b0,0xdddddd,
        0x686868,0xff6060,0x50ff70,0xffe060,0x5080ff,0xff80ff,0x50ffff,0xffffff};
    unsigned best=0,dist=~0U;
    for(unsigned i=0;i<16;i++) {
        int dr=(int)r-(int)(colors[i]>>16),dg=(int)g-(int)((colors[i]>>8)&255),db=(int)b-(int)(colors[i]&255);
        unsigned d=dr*dr+dg*dg+db*db;
        if(d<dist) { dist=d;best=i; }
    }
    return best;
}
static unsigned indexed(unsigned n)
{
    static const unsigned levels[]={0,95,135,175,215,255};
    if(n<16) return n;
    if(n>=232) { unsigned g=8+10*(n-232);return rgb(g,g,g); }
    n-=16;
    return rgb(levels[n/36],levels[n/6%6],levels[n%6]);
}
static void attributes(struct vt *v)
{
    struct vt_cell *pen=&page(v)->cur.pen;
    unsigned *a=v->params;
    for(unsigned i=0;i<=v->index;i++) {
        unsigned n=a[i];
        if(!n) *pen=normal();
        else if(n==1) pen->style|=BOLD;
        else if(n==4) pen->style|=UNDER;
        else if(n==7) pen->style|=INVERSE;
        else if(n==22) pen->style&=~BOLD;
        else if(n==24) pen->style&=~UNDER;
        else if(n==27) pen->style&=~INVERSE;
        else if(n>=30 && n<=37) pen->fg=n-30;
        else if(n>=40 && n<=47) pen->bg=n-40;
        else if(n>=90 && n<=97) pen->fg=n-90+8;
        else if(n>=100 && n<=107) pen->bg=n-100+8;
        else if(n==39) pen->fg=7;
        else if(n==49) pen->bg=0;
        else if((n==38 || n==48) && i<v->index) {
            unsigned kind=a[++i],color;
            if(kind==5 && i<v->index) color=indexed(minval(a[++i],255));
            else if(kind==2 && i+3<=v->index) {
                color=rgb(minval(a[i+1],255),minval(a[i+2],255),minval(a[i+3],255));i+=3;
            } else break;
            if(n==38) pen->fg=color;else pen->bg=color;
        }
    }
}
static void respond(struct vt *v,const char *s,unsigned n)
{
    if(n<=sizeof v->queue-v->queued) { memcpy(v->queue+v->queued,s,n);v->queued+=n; }
}
static unsigned decimal(char *out,unsigned n)
{
    unsigned i=0;
    if(n>=100) out[i++]='0'+n/100;
    if(n>=10) out[i++]='0'+n/10%10;
    out[i++]='0'+n%10;return i;
}
static void mode(struct vt *v,unsigned n,unsigned set)
{
    struct vt_page *p=page(v);
    if(!v->private_mode) { if(n==4) v->insert=set;return; }
    switch(n) {
    case 1:v->application=set;break;
    case 6:v->origin=set;p->cur.x=0;p->cur.y=set?p->top:0;break;
    case 7:v->autowrap=set;break;
    case 25:v->visible=set;break;
    case 1048:if(set) p->saved=p->cur;else p->cur=p->saved;break;
    case 47:case 1047:case 1049:
        if(set!=v->alt) {
            v->alt=set;
            if(set && n!=47) reset_page(v);
            repaint(v);
        }
        break;
    }
}
static void csi(struct vt *v,unsigned ch)
{
    struct vt_page *p=page(v);
    struct vt_cursor *c=&p->cur;
    unsigned arg=v->params[0],n=arg?arg:1,b=v->params[1];
    unsigned lo=v->origin?p->top:0,hi=v->origin?p->bottom:v->rows-1;
    if(ch=='m') { if(!v->private_mode) attributes(v);return; }
    if(ch=='h'||ch=='l') {
        for(unsigned i=0;i<=v->index;i++) mode(v,v->params[i],ch=='h');
        return;
    }
    if(v->private_mode) return;
    if(ch!='n' && ch!='b') p->wrap=0;
    switch(ch) {
    case 'A':case 'F':c->y=c->y>lo+n?c->y-n:lo;if(ch=='F') c->x=0;break;
    case 'B':case 'e':case 'E':c->y=minval(c->y+n,hi);if(ch=='E') c->x=0;break;
    case 'C':case 'a':c->x=minval(c->x+n,v->cols-1);break;
    case 'D':c->x=c->x>n?c->x-n:0;break;
    case 'G':case 96:c->x=minval(n,v->cols)-1;break;
    case 'd':c->y=minval(lo+n-1,hi);break;
    case 'H':case 'f':c->y=minval(lo+n-1,hi);c->x=bound(b,1,v->cols)-1;break;
    case 's':p->saved=*c;break;
    case 'u':*c=p->saved;break;
    case 'K':
        if(arg<=2) erase(v,c->y,arg?0:c->x,arg==1?c->x+1:v->cols);
        break;
    case 'J':
        if(arg>2) break;
        for(unsigned y=arg?0:c->y;y<(arg==1?c->y+1:v->rows);y++)
            erase(v,y,!arg && y==c->y?c->x:0,arg==1 && y==c->y?c->x+1:v->cols);
        break;
    case 'X':erase(v,c->y,c->x,minval(c->x+n,v->cols));break;
    case '@':case 'P':shift_cells(v,n,ch=='@');break;
    case 'L':case 'M':
        if(c->y>=p->top && c->y<=p->bottom) scroll(v,c->y,p->bottom,n,ch=='L');
        break;
    case 'S':case 'T':scroll(v,p->top,p->bottom,n,ch=='T');break;
    case 'r':
        if(!b) b=v->rows;
        if(n<b && b<=v->rows) {
            p->top=n-1;p->bottom=b-1;c->x=0;c->y=v->origin?p->top:0;
        }
        break;
    case 'b':if(v->last) for(unsigned i=0;i<minval(n,v->cols);i++) glyph(v,v->last);break;
    case 'Z':while(n-- && c->x) c->x=(c->x-1)&~7U;break;
    case 'c':respond(v,"\033[?1;2c",7);break;
    case 'n':
        if(arg==5) respond(v,"\033[0n",4);
        if(arg==6) {
            char s[16]="\033[";
            unsigned i=2+decimal(s+2,c->y>=lo?c->y-lo+1:1);
            s[i++]=';';i+=decimal(s+i,c->x+1);s[i++]='R';respond(v,s,i);
        }
        break;
    }
}
static void consume(struct vt *v,unsigned ch)
{
    struct vt_page *p=page(v);
    struct vt_cursor *c=&p->cur;
    if(ch==24 || ch==26) { v->state=TEXT;v->utf_left=0;return; }
    if(v->state==STRING || v->state==STRING_ESC) {
        if(ch==7 || (v->state==STRING_ESC && ch=='\\')) v->state=TEXT;
        else v->state=ch==27?STRING_ESC:STRING;
        return;
    }
    if(ch==27) { v->state=ESC;v->utf_left=0;return; }
    if(ch<32) {
        switch(ch) {
        case 8:if(c->x) c->x--;p->wrap=0;break;
        case 9:c->x=minval((c->x+8)&~7U,v->cols-1);p->wrap=0;break;
        case 10:case 11:case 12:line(v,0);break;
        case 13:c->x=p->wrap=0;break;
        case 14:v->shift=1;break;
        case 15:v->shift=0;break;
        }
        return;
    }
    if(v->state==CSI) {
        unsigned *n=&v->params[v->index];
        if(ch>='0' && ch<='9') *n=minval(*n*10+ch-'0',9999);
        else if(ch==';'||ch==':') {
            if(v->index+1<sizeof v->params/sizeof *n) v->index++;
            else v->invalid=1;
        } else if(ch=='?') v->private_mode=1;
        else if(ch>=64 && ch<=126) {
            v->state=TEXT;if(!v->invalid) csi(v,ch);
        } else v->invalid=1;
        return;
    }
    if(v->state==CHARSET) {
        v->graphic=(v->graphic&~v->charset)|(ch=='0'?v->charset:0);
        v->state=TEXT;return;
    }
    if(v->state==IGNORE) { if(ch>=48) v->state=TEXT;return; }
    if(v->state==ESC) {
        v->state=TEXT;
        switch(ch) {
        case '[':v->state=CSI;v->index=v->invalid=v->private_mode=0;
            memset(v->params,0,sizeof v->params);break;
        case ']':case 'P':case '^':case '_':case 'X':v->state=STRING;break;
        case '(':case ')':v->charset=ch=='('?1:2;v->state=CHARSET;break;
        case '7':p->saved=*c;break;
        case '8':*c=p->saved;p->wrap=0;break;
        case 'D':line(v,0);break;
        case 'E':c->x=0;line(v,0);break;
        case 'M':line(v,1);break;
        case 'c':vt_init(v,v->cols,v->rows);break;
        case 'Z':respond(v,"\033[?1;2c",7);break;
        default:if(ch<48) v->state=IGNORE;
        }
        return;
    }
    if(ch==127) return;
    if(ch>=128) {
        if(ch>=192) {
            v->utf_left=ch<224?1:ch<240?2:3;
            v->utf_value=ch&(63U>>v->utf_left);return;
        }
        if(!v->utf_left) return;
        v->utf_value=(v->utf_value<<6)|(ch&63);
        if(--v->utf_left) return;
        unsigned u=v->utf_value;
        ch=u==0x2500?'-':u==0x2502?'|':u>=0x2500 && u<=0x257f?'+':'?';
    } else if((v->graphic&(1U<<v->shift)) && ch>='j' && ch<='x')
        ch=ch=='q'?'-':ch=='x'?'|':'+';
    v->utf_left=0;
    glyph(v,ch);
}
void vt_feed(struct vt *v,const uint8_t *bytes,unsigned n)
{
    if(n) v->changed=1;
    while(n--) consume(v,*bytes++);
}

/* Convert ANSI color order to the PC-style WinMan palette. */
static unsigned palette(unsigned n)
{
    return (n&10)|((n&1)<<2)|((n&4)>>2);
}
struct output {
    vt_write_fn write;
    void *ctx;
    uint8_t buf[512];
    unsigned used;
};
static int drain(struct output *o)
{
    int rc=o->used?o->write(o->ctx,o->buf,o->used):0;
    o->used=0;
    return rc;
}
static void emit(struct output *o,unsigned a,unsigned b,unsigned c)
{
    o->buf[o->used++]=a;o->buf[o->used++]=b;o->buf[o->used++]=c;
}
static void style(struct output *o,struct vt_cell *prev,struct vt_cell next)
{
    if(next.style&INVERSE) { unsigned tmp=next.fg;next.fg=next.bg;next.bg=tmp; }
    if(prev->fg!=next.fg) emit(o,27,0x32,palette(next.fg));
    if(prev->bg!=next.bg) emit(o,27,0x33,palette(next.bg));
    if((prev->style^next.style)&BOLD) emit(o,27,0x3d,!!(next.style&BOLD));
    if((prev->style^next.style)&UNDER) {
        o->buf[o->used++]=31;o->buf[o->used++]=(next.style&UNDER)?0x22:0x23;
    }
    *prev=next;
}
int vt_flush(struct vt *v,vt_write_fn write,void *ctx)
{
    if(!v->changed) return 0;
    struct output o={.write=write,.ctx=ctx};
    struct vt_page *p=page(v);
    struct vt_cell prev=normal();
    emit(&o,5,0x24,1);
    o.buf[o.used++]=5;o.buf[o.used++]=0x20;
    for(unsigned y=0;y<v->rows;y++) {
        if(!v->right[y]) continue;
        emit(&o,2,32+v->left[y],32+y);
        for(unsigned x=v->left[y];x<v->right[y];x++) {
            struct vt_cell cell=p->cells[y][x];
            style(&o,&prev,cell);
            o.buf[o.used++]=cell.ch;
            if(o.used>sizeof o.buf-32 && drain(&o)) return -1;
        }
        v->left[y]=VT_COLS;v->right[y]=0;
    }
    style(&o,&prev,normal());
    emit(&o,2,32+p->cur.x,32+p->cur.y);
    o.buf[o.used++]=5;o.buf[o.used++]=v->visible?0x21:0x20;
    v->changed=0;
    return drain(&o);
}
int vt_finish(struct vt *v,vt_write_fn write,void *ctx)
{
    if(v->alt) { v->alt=0;repaint(v); }
    int rc=vt_flush(v,write,ctx);
    const uint8_t end[]={5,0x24,0};
    return write(ctx,end,sizeof end) || rc;
}
void vt_key_timeout(struct vt *v)
{
    if(v->key_state) respond(v,"\033[",v->key_state);
    v->key_state=0;
}
void vt_key(struct vt *v,uint8_t ch)
{
    if(v->key_state==1 && ch=='[') { v->key_state=2;return; }
    if(v->key_state==2 && ch>='A' && ch<='D') {
        respond(v,v->application?"\033O":"\033[",2);v->key_state=0;
    } else if(v->key_state) vt_key_timeout(v);
    if(ch==27) v->key_state=1;
    else respond(v,(const char *)&ch,1);
}
