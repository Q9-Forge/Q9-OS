#pragma once
#include "wire.h"
#include "q9io_abi.h"

/* One outstanding SFTP v3 request. Keep memory bounded on small ports. */
enum { FX_INIT=1, FX_VERSION=2, FX_OPEN=3, FX_CLOSE=4, FX_READ=5, FX_WRITE=6,
       FX_STATUS=101, FX_HANDLE=102, FX_DATA=103, BLOCK=1024 };
struct copy_paths { char local[192],remote[192]; int upload; };

static int exchange_bytes(WOLFSSH *ssh,byte *p,unsigned n,int send)
{
    unsigned idle=0;
    while(n) {
        int r=send?wolfSSH_stream_send(ssh,p,n):wolfSSH_stream_read(ssh,p,n);
        if(r>0 && (unsigned)r<=n) { p+=r;n-=r;idle=0;continue; }
        int e=wolfSSH_get_error(ssh);
        if((e!=WS_WANT_READ && e!=WS_WANT_WRITE && e!=WS_CHAN_RXD) ||
           ++idle>3000 || q9_sleep(1)<0) return -1;
    }
    return 0;
}
struct packet { byte buf[4096]; unsigned id; };

static int request(WOLFSSH *ssh,struct packet *p,unsigned op,unsigned end)
{
    byte *b=p->buf;
    unsigned id=op==FX_INIT?3:++p->id;
    put(b,end-4);b[4]=op;put(b+5,id);
    if(exchange_bytes(ssh,b,end,1) || exchange_bytes(ssh,b,4,0)) return -1;
    unsigned len=get(b);
    if(len<5 || len>sizeof p->buf-4 || exchange_bytes(ssh,b+4,len,0) ||
       get(b+5)!=id) return -1;
    return (int)len-5;
}
static int status_ok(int n,const byte *b)
{
    return n>=4 && b[4]==FX_STATUS && !get(b+9);
}
static int copy_file(WOLFSSH *ssh,const struct copy_paths *paths)
{
    struct packet p={0};
    byte *b=p.buf,handle[256];
    int upload=paths->upload;
    if(request(ssh,&p,FX_INIT,9)<0 || b[4]!=FX_VERSION) {
        q9_putln(2,"SFTP v3 negotiation failed");return -1;
    }
    int file=upload?q9_open(paths->local,Q9_READ):
        q9_create(paths->local,Q9_WRITE|Q9A_MODE_EXCL,Q9A_PERM_DEFAULT);
    if(file<0) { q9_putln(2,"Cannot open source or create new destination");return -1; }
    int ok=0;
    unsigned size=0,offset=0,len=textlen(paths->remote);
    if(upload && q9_getstat(file,Q9A_SS_SIZE,&size)) goto done;
    put(b+9,len);memcpy(b+13,paths->remote,len);
    /* READ or WRITE | CREAT | EXCL. Never truncate an existing file. */
    put(b+13+len,upload?0x2a:1);put(b+17+len,0);
    int n=request(ssh,&p,FX_OPEN,21+len);
    if(n<4 || b[4]!=FX_HANDLE || get(b+9)>sizeof handle || get(b+9)!=(unsigned)n-4) {
        q9_putln(2,"Remote open failed (destination must be new)");goto done;
    }
    unsigned h=get(b+9);
    memcpy(handle,b+13,h);
    for(;;) {
        put(b+9,h);memcpy(b+13,handle,h);
        put(b+13+h,0);put(b+17+h,offset);
        if(upload) {
            if(offset==size) { ok=1;break; }
            unsigned count=size-offset>BLOCK?BLOCK:size-offset;
            int r=q9_read(file,b+25+h,count);
            if(r<=0 || (unsigned)r>count) break;
            put(b+21+h,r);
            n=request(ssh,&p,FX_WRITE,25+h+r);
            if(!status_ok(n,b)) break;
            offset+=r;
        } else {
            put(b+21+h,BLOCK);
            n=request(ssh,&p,FX_READ,25+h);
            if(n>=4 && b[4]==FX_STATUS && get(b+9)==1) { ok=1;break; }
            if(n<=4 || b[4]!=FX_DATA || get(b+9)!=(unsigned)n-4 ||
               n-4>BLOCK || (unsigned)n-4>~0U-offset) break;
            if(q9_write(file,b+13,n-4)!=n-4) break;
            offset+=n-4;
        }
    }
    put(b+9,h);memcpy(b+13,handle,h);
    n=request(ssh,&p,FX_CLOSE,13+h);
    if(!status_ok(n,b)) ok=0;
done:
    if(q9_close(file)) ok=0;
    if(!ok) {
        if(!upload) q9_delete(paths->local,0);
        q9_putln(2,upload?"Copy failed; check remote file for partial data":"Download failed");
        return -1;
    }
    q9_putu32(1,offset);q9_putln(1," bytes copied");
    return 0;
}
