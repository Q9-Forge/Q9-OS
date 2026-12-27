/* Explicit, bounded bench test. Only the serial-paired peer may connect. */
#include "q9help.h"
#include "q9socket.h"
enum { CLIENTS=2, PORT=19009 };
struct client { int fd;unsigned sent,len,total,closing;uint8_t data[440]; };

static int step(struct client *c)
{
    int rc;
    if(c->closing) {
        struct q9_socket_info a;
        rc=q9_getstat(c->fd,Q9_SS_ENDPOINT,&a);
        if(rc<0) return rc;
        return (a.flags&Q9_SOCK_FINISHED)?1:0;
    }
    if(c->sent==c->len) {
        rc=q9_read(c->fd,c->data,sizeof c->data);
        if(rc==-Q9_ERR_EOF) {
            rc=q9_shutdown(c->fd);
            if(!rc) c->closing=1;
            return rc;
        }
        if(rc<=0) return rc;
        c->sent=0;c->len=rc;
    }
    rc=q9_write(c->fd,c->data+c->sent,c->len-c->sent);
    if(rc<0) return rc;
    c->sent+=rc;c->total+=rc;
    return 0;
}
int32_t q9_main(void *state,const Q9X_ForkParam *fp)
{
    if (fp && q9_help_requested(fp->params, fp->param_size)) {
        q9_putln(1, "Usage: tcpecho [port]");
        return 0;
    }
    (void)state;(void)fp;
    struct client clients[CLIENTS]={0};
    int listener=q9_socket(Q9_SOCK_STREAM);
    if(listener<0) { q9_putln(2,"Cannot open /sock");return -listener; }
    int rc=q9_socket_control(listener,Q9_SS_BIND,0,PORT,0,Q9_SOCK_PAIRED);
    if(rc<0) { q9_putln(2,"Bind failed. Check serial pairing.");q9_close(listener);return -rc; }
    rc=q9_listen(listener,CLIENTS);
    unsigned accepted=0,done=0;
    int next=-1;
    if(!rc) q9_putln(1,"TCP echo ready for paired peer");
    for(unsigned tick=0;!rc && tick<6000 && done<CLIENTS;tick++) {
        if(accepted<CLIENTS) {
            if(next<0) next=q9_socket(Q9_SOCK_STREAM);
            if(next<0) { rc=next;break; }
            int result=q9_socket_control(next,Q9_SS_ACCEPT,0,0,listener,0);
            if(!result) { clients[accepted++].fd=next;next=-1; }
            else if(result!=-Q9_ERR_EAGAIN) { rc=result;break; }
        }
        for(unsigned i=0;i<accepted;i++) {
            struct client *c=&clients[i];
            if(c->fd<0) continue;
            int result=step(c);
            if(result==-Q9_ERR_EAGAIN) continue;
            if(result<0) { rc=result;break; }
            if(result) {
                q9_close(c->fd);c->fd=-1;done++;
                q9_puts(1,"Echoed ");q9_putu32(1,c->total);q9_putln(1," bytes");
            }
        }
        if(!rc) rc=q9_sleep(2);
    }
    if(next>=0) q9_close(next);
    for(unsigned i=0;i<accepted;i++) if(clients[i].fd>=0) q9_close(clients[i].fd);
    q9_close(listener);
    if(done==CLIENTS) { q9_putln(1,"TCP echo complete");return 0; }
    q9_putln(2,"TCP echo stopped");
    q9_perr(2,rc<0?-rc:Q9_ERR_NOTRDY);
    return rc<0?-rc:Q9_ERR_NOTRDY;
}
