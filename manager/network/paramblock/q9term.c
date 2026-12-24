/* Foreground, single-pairing lab server. Only the paired Mac may connect.
 * No shell is forked until a complete authenticated OPEN arrives. */
#include "q9help.h"
#include "q9socket.h"
#include "q9pty.h"
#include "q9query.h"
#include "../common/terminal_record.h"

enum { PORT=19010, CLIENTS=2, START_TICKS=6000, IDLE_TICKS=45000 };
struct session {
    int fd,master,pid;
    unsigned unit,in_size,in_at,out_size,out_at,idle,closing;
    uint32_t rx,tx;
    uint8_t in[TERM_MAX],out[TERM_MAX];
};
static struct session sessions[CLIENTS];
static uint8_t key[32];
static unsigned used;

static int claim_key(void)
{
    uint8_t b[Q9_QUERY_SIZE]={0};
    q9_putle16(b,Q9X_PB_CODE,Q9_SVC_Q9_QUERY);
    q9_putle16(b,Q9X_PB_EDITION,Q9X_SVC_EDITION);
    q9_putle32(b,Q9X_PB_PARAMSIZE,sizeof b);
    q9_putle32(b,Q9_NET_OP,Q9_TERM_CLAIM);
    int ok=!q9rt_syscall(b) && q9_getle16(b,Q9_NET_LENGTH)==sizeof key;
    if(ok) memcpy(key,b+Q9_NET_DATA,sizeof key);
    term_clear(b,sizeof b);
    return ok;
}
static int receive(struct session *s)
{
    if(!s->in_at) {
        unsigned want=s->in_size<TERM_HEADER?TERM_HEADER:term_size(s->in);
        if(!want) return -1;
        int n=q9_read(s->fd,s->in+s->in_size,want-s->in_size);
        if(n==-Q9_ERR_EAGAIN) return 0;
        if(n<=0) return -1;
        s->in_size+=n;
        if(s->in_size==TERM_HEADER || s->in_size<want) return 0;
        unsigned unit=s->in[0];
        if(unit>=CLIENTS || !term_valid(key,s->in,want,unit,s->rx)) return -1;
        if(!s->rx) {
            if(s->in[1]!=TERM_OPEN || (used&(1U<<unit))) return -1;
            used|=1U<<unit;
            s->unit=unit;
            s->master=q9_pty_shell(unit,&s->pid);
            if(s->master<0) return -1;
            s->out_size=term_seal(key,s->out,128+unit,TERM_OPEN,s->tx++,0);
        } else if(unit!=s->unit || s->in[1]!=TERM_DATA) return -1;
        s->rx++;
        s->idle=0;s->in_at=TERM_HEADER;
    }
    unsigned left=s->in_size-TERM_TAG-s->in_at;
    if(left) {
        int n=q9_write(s->master,s->in+s->in_at,left);
        if(n==-Q9_ERR_EAGAIN) return 0;
        if(n<=0) return -1;
        s->in_at+=n;
        if((unsigned)n<left) return 0;
    }
    s->in_at=s->in_size=0;
    return 0;
}
static int pump(struct session *s)
{
    if(++s->idle>(s->closing?500U:s->rx?IDLE_TICKS:500U)) return -1;
    if(s->closing==2) {
        struct q9_socket_info info;
        int rc=q9_getstat(s->fd,Q9_SS_ENDPOINT,&info);
        if(rc==-Q9_ERR_EAGAIN) return 0;
        return rc<0 || (info.flags&Q9_SOCK_FINISHED)?-1:0;
    }
    if(!s->closing && receive(s)<0) return -1;
    if(s->master<0) return 0;
    if(!s->out_size && !s->closing) {
        int n=q9_read(s->master,s->out+TERM_HEADER,TERM_LIMIT);
        if(n==-Q9_ERR_EAGAIN) return 0;
        if(n==-Q9_ERR_EOF) { s->closing=1;s->idle=0;n=0; }
        if(n<0) return -1;
        s->out_size=term_seal(key,s->out,128+s->unit,n?TERM_DATA:TERM_CLOSE,s->tx++,n);
        if(!s->out_size) return -1;
    }
    if(s->out_size) {
        int n=q9_write(s->fd,s->out+s->out_at,s->out_size-s->out_at);
        if(n==-Q9_ERR_EAGAIN) return 0;
        if(n<=0) return -1;
        s->idle=0;s->out_at+=n;
        if(s->out_at<s->out_size) return 0;
        s->out_at=s->out_size=0;
    }
    if(s->closing) {
        int rc=q9_shutdown(s->fd);
        if(rc==-Q9_ERR_EAGAIN) return 0;
        if(rc<0) return -1;
        s->closing=2;
    }
    return 0;
}
static void finish(struct session *s)
{
    if(s->master>=0) {
        q9_close(s->master);
        if(!s->closing && s->pid>0) q9_send(s->pid,0);
    }
    if(s->fd>=0) q9_close(s->fd);
    term_clear(s,sizeof *s);
    s->fd=s->master=-1;
}
int32_t q9_main(void *state,const Q9X_ForkParam *fp)
{
    if (fp && q9_help_requested(fp->params, fp->param_size)) {
        q9_putln(1, "Usage: q9term");
        return 0;
    }
    (void)state;(void)fp;
    int listener=q9_socket(Q9_SOCK_STREAM);
    if(listener<0) return -listener;
    int rc=q9_socket_control(listener,Q9_SS_BIND,0,PORT,0,Q9_SOCK_PAIRED);
    if(!rc) rc=q9_listen(listener,CLIENTS);
    if(rc || !claim_key()) {
        q9_putln(2,"Terminal pairing required. Listener closed.");
        q9_close(listener);
        return Q9_ERR_PERMIT;
    }
    q9_putln(1,"Paired terminal ready. Trusted LAN only. Text is not encrypted.");
    for(unsigned i=0;i<CLIENTS;i++) sessions[i].fd=sessions[i].master=-1;
    int next=-1;
    for(unsigned tick=0;!rc;tick++) {
        unsigned active=0;
        int accepting=tick<START_TICKS && used!=3;
        if(!accepting && listener>=0) { q9_close(listener);listener=-1; }
        for(unsigned i=0;i<CLIENTS;i++) {
            struct session *s=&sessions[i];
            if(s->fd<0 && accepting) {
                if(next<0) next=q9_socket(Q9_SOCK_STREAM);
                if(next<0) { rc=next;break; }
                int n=q9_socket_control(next,Q9_SS_ACCEPT,0,0,listener,0);
                if(n==-Q9_ERR_EAGAIN) continue;
                if(n<0) { rc=n;break; }
                s->fd=next;next=-1;
            }
            if(s->fd<0) continue;
            if(pump(s)<0) finish(s);
            else active++;
        }
        if(!active && !accepting) break;
        if(!rc) rc=q9_sleep(2);
    }
    if(next>=0) q9_close(next);
    if(listener>=0) q9_close(listener);
    for(unsigned i=0;i<CLIENTS;i++) finish(&sessions[i]);
    term_clear(key,sizeof key);
    uint32_t status;
    while(q9_wait(&status)>0) {}
    q9_putln(1,"Terminal service closed");
    return rc<0?-rc:0;
}
