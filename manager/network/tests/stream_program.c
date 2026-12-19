/* QEMU guest only. Reuse a PID with live connections left by the last run. */
#include "q9stream.h"
#include "q9socket.h"
#define CHECK(x) do { if(!(x)) { q9_putln(2,"stream failed " #x);return Q9_ERR_NOTRDY; } } while(0)
static int connected(int h)
{
    for(int i=0;i<32;i++) {
        int rc=q9_conn_status(h);
        if(rc) return rc;
    }
    return 0;
}
int32_t q9_main(void *state,const Q9X_ForkParam *fp)
{
    (void)state;
    const uint32_t peer=0xc0000201;
    if(fp && fp->param_size && fp->params[0]=='l') {
        unsigned old=0;
        for(unsigned i=1;i<fp->param_size && fp->params[i]>='0' && fp->params[i]<='9';i++)
            old=old*10+fp->params[i]-'0';
        if(old) CHECK(q9_conn_status(old)==-Q9_ERR_PARAM);
        int h=q9_conn_open(peer,9001);
        CHECK(h>0);
        CHECK(connected(h)==1);
        q9_puts(1,"opened ");q9_putu32(1,h);q9_putln(1,"");
        return 0;
    }
    int fd=q9_socket(Q9_SOCK_STREAM);
    CHECK(fd>=0);
    struct q9_socket_info info={0};
    struct q9_socket_stats stats;
    CHECK(q9_getstat(fd,Q9_SS_NETSTATS,&stats)==-Q9_ERR_BMODE);
    int ctrl=q9_socket(Q9_SOCK_CONTROL);
    CHECK(ctrl>=0 && q9_getstat(ctrl,Q9_SS_NETSTATS,NULL)==-Q9_ERR_PARAM);
    CHECK(!q9_getstat(ctrl,Q9_SS_NETSTATS,&stats) && stats.version==1);
    CHECK(q9_be_get(stats.rx,4)>0 && q9_be_get(stats.tx,4)>0);
    struct q9_tcp_stats tcp;
    CHECK(q9_getstat(ctrl,Q9_SS_TCPSTATS,NULL)==-Q9_ERR_PARAM);
    CHECK(!q9_getstat(ctrl,Q9_SS_TCPSTATS,&tcp) && tcp.version==1);
    CHECK(!q9_close(ctrl));
    CHECK(q9_getstat(fd,Q9_SS_IFINFO,NULL)==-Q9_ERR_PARAM);
    CHECK(q9_setstat(fd,Q9_SS_BIND,&info)==-Q9_ERR_PARAM);
    CHECK(q9_accept(fd)==-Q9_ERR_PARAM);
    CHECK(!q9_bind(fd,0,19010));
    CHECK(!q9_listen(fd,2));
    int duplicate=q9_dup(fd);
    CHECK(duplicate>=0 && !q9_close(fd));
    CHECK(q9_accept(duplicate)==-Q9_ERR_EAGAIN);
    CHECK(!q9_close(duplicate) && !q9_sleep(2));
    fd=q9_socket(Q9_SOCK_STREAM);
    CHECK(fd>=0 && !q9_bind(fd,0,19010));
    CHECK(!q9_close(fd) && !q9_sleep(2));
    fd=q9_socket(Q9_SOCK_STREAM);
    CHECK(fd>=0 && !q9_connect(fd,peer,9001));
    CHECK(!q9_sleep(5) && !q9_getstat(fd,Q9_SS_ENDPOINT,&info));
    CHECK(q9_be_get(info.peer,4)==peer && q9_be_get(info.remote_port,2)==9001);
    duplicate=q9_dup(fd);
    CHECK(duplicate>=0 && !q9_close(fd));
    uint8_t bytes[4]={1,0,2,3};
    CHECK(q9_write(duplicate,bytes,4)==4 && !q9_sleep(3));
    bytes[0]=0;
    CHECK(q9_read(duplicate,bytes,4)==4 && bytes[0]==1 && bytes[3]==3);
    CHECK(!q9_close(duplicate) && !q9_sleep(2));
    q9_putln(1,"sock path verified");
    int h=q9_conn_open(peer,9001);
    CHECK(h>0);
    CHECK(connected(h)==1);
    uint8_t buf[509];
    unsigned sent=0,received=0;
    CHECK(q9_conn_recv(h,buf,sizeof buf)==-Q9_ERR_EAGAIN);
    while(sent<4096) {
        unsigned n=4096-sent;
        if(n>sizeof buf) n=sizeof buf;
        for(unsigned i=0;i<n;i++) buf[i]=(uint8_t)((sent+i)*13);
        int rc=q9_conn_send(h,buf,n);
        CHECK(rc>0 && (unsigned)rc<=n);
        sent+=rc;
        while(received<sent) {
            rc=q9_conn_recv(h,buf,193);
            CHECK(rc>0 && rc<=193);
            for(int i=0;i<rc;i++) CHECK(buf[i]==(uint8_t)(received++*13));
        }
    }
    CHECK(q9_conn_shutdown(h)==0);
    CHECK(q9_conn_recv(h,buf,sizeof buf)==0);
    CHECK(q9_conn_release(h)==0);
    CHECK(q9_conn_status(h)==-Q9_ERR_PARAM);
    q9_putln(1,"stream verified");
    return 0;
}
