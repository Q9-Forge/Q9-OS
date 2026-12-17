/* Optional integration test. Frames go only to an in-process SLiRP instance.
 * Its virtual host maps to a temporary loopback-only echo listener. */
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <libslirp.h>
#include "../common/service.h"

enum { CLIENTS=2, TOTAL=65539, FRAMES=64 };
static Slirp *bridge;
static struct q9_net_service net;
static struct { uint8_t data[1600];unsigned size; } frames[FRAMES];
static unsigned head,tail;
static struct pollfd fds[32];
static unsigned used,dropped;
static int listener;
static int64_t ns(void *ctx)
{
    (void)ctx;
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return (int64_t)t.tv_sec*1000000000+t.tv_nsec;
}
static uint32_t millis(void) { return (uint32_t)(ns(NULL)/1000000); }
static slirp_ssize_t enqueue(const void *buf,size_t size,void *ctx)
{
    (void)ctx;
    assert(size<=sizeof frames[0].data && tail-head<FRAMES);
    unsigned i=tail++%FRAMES;
    memcpy(frames[i].data,buf,size);frames[i].size=size;
    return size;
}
static int64_t driver(void *ctx,uint64_t op,uintptr_t a,uintptr_t n)
{
    (void)ctx;
    if(op==Q9D_WRITE) {
        assert(n<=1514);
        /* Lose one full data segment on the wire. The second connection
         * must still progress while the first waits for retransmission. */
        const uint8_t *frame=(const void *)a;
        if(!dropped && n==54+Q9_TCP_LAN_MSS && frame[23]==6) { dropped=1;return 0; }
        slirp_input(bridge,(void *)a,(int)n);
        return 0;
    }
    assert(op==Q9D_READ);
    if(head==tail) return 0;
    unsigned i=head++%FRAMES;
    assert(frames[i].size<=n);
    memcpy((void *)a,frames[i].data,frames[i].size);
    return frames[i].size;
}
static void noop(void *ctx) { (void)ctx; }
static void reg_socket(slirp_os_socket fd,void *ctx) { (void)fd;(void)ctx; }
static void guest_error(const char *message,void *ctx)
{ (void)ctx;(void)message;assert(0); }
static int add_fd(slirp_os_socket fd,int events,void *ctx)
{
    (void)ctx;assert(used<32);
    short mask=0;
    if(events&SLIRP_POLL_IN) mask|=POLLIN;
    if(events&SLIRP_POLL_OUT) mask|=POLLOUT;
    if(events&SLIRP_POLL_PRI) mask|=POLLPRI;
    fds[used]=(struct pollfd){fd,mask,0};
    return used++;
}
static int events(int i,void *ctx)
{
    (void)ctx;assert((unsigned)i<used);
    int result=0,r=fds[i].revents;
    if(r&POLLIN) result|=SLIRP_POLL_IN;
    if(r&POLLOUT) result|=SLIRP_POLL_OUT;
    if(r&POLLPRI) result|=SLIRP_POLL_PRI;
    if(r&POLLERR) result|=SLIRP_POLL_ERR;
    if(r&POLLHUP) result|=SLIRP_POLL_HUP;
    return result;
}
static void step(void)
{
    q9_net_step(&net);
    uint32_t wait=head==tail?2:0;
    used=0;
    slirp_pollfds_fill_socket(bridge,&wait,add_fd,NULL);
    int result=poll(fds,used,wait);
    assert(result>=0 || errno==EINTR);
    slirp_pollfds_poll(bridge,result<0,events,NULL);
}
static void *echo_worker(void *unused)
{
    (void)unused;
    int fd=accept(listener,NULL,NULL);
    assert(fd>=0);
    uint8_t data[739];
    unsigned total=0;
    for(;;) {
        ssize_t n=read(fd,data,sizeof data);
        assert(n>=0);
        if(!n) break;
        total+=(unsigned)n;
        for(ssize_t i=0;i<n;) {
            ssize_t sent=write(fd,data+i,n-i);
            assert(sent>0);i+=sent;
        }
    }
    assert(total==TOTAL);
    close(fd);
    return NULL;
}
static uint8_t pattern(unsigned offset,unsigned id)
{ return (uint8_t)(offset*17U+(offset>>8)+id*53U); }
/* Native TCP clients connect through a loopback-only SLiRP forward.
 * Keep both streams open until both have been accepted. */
static void inbound(struct sockaddr_in local)
{
    int available=socket(AF_INET,SOCK_STREAM,0);
    socklen_t len=sizeof local;
    local.sin_port=0;
    assert(available>=0 && !bind(available,(struct sockaddr *)&local,len));
    assert(!getsockname(available,(struct sockaddr *)&local,&len));
    close(available);
    struct in_addr guest={.s_addr=htonl(net.iface.address)};
    assert(!slirp_add_hostfwd(bridge,0,local.sin_addr,ntohs(local.sin_port),guest,19009));
    assert(!q9_stream_bind(&net,41,0,19009,net.iface.gateway));
    assert(q9_stream_bind(&net,42,0,19009,0)==Q9_STREAM_FULL);
    assert(!q9_stream_listen(&net,41,CLIENTS));
    assert(q9_stream_accept(&net,41)==Q9_STREAM_AGAIN);
    int fd[CLIENTS],id[CLIENTS];
    uint8_t data[CLIENTS][4099];
    for(unsigned i=0;i<CLIENTS;i++) {
        fd[i]=socket(AF_INET,SOCK_STREAM,0);
        assert(fd[i]>=0 && !connect(fd[i],(struct sockaddr *)&local,len));
        for(unsigned j=0;j<sizeof data[i];j++) data[i][j]=pattern(j,i);
        assert(write(fd[i],data[i],sizeof data[i])==sizeof data[i]);
        assert(!shutdown(fd[i],SHUT_WR));
        step();
    }
    uint32_t start=millis();
    for(unsigned i=0;i<CLIENTS;i++) {
        do {
            assert(millis()-start<8000);
            step();id[i]=q9_stream_accept(&net,41);
        } while(id[i]==Q9_STREAM_AGAIN);
        assert(id[i]>0);
    }
    q9_stream_unbind(&net,41);
    unsigned done=0;
    while(done<CLIENTS) {
        assert(millis()-start<15000);
        step();
        for(unsigned i=0;i<CLIENTS;i++) {
            if(!id[i]) continue;
            uint8_t buf[131];
            int n=q9_stream_read(&net,id[i],buf,sizeof buf);
            if(n==Q9_STREAM_AGAIN) continue;
            assert(n>=0);
            if(!n) {
                assert(!q9_stream_shutdown(&net,id[i]));
                id[i]=0;done++;
            } else {
                for(int sent=0;sent<n;) {
                    int rc=q9_stream_write(&net,id[i],buf+sent,n-sent);
                    assert(rc>0 || rc==Q9_STREAM_AGAIN);
                    if(rc>0) sent+=rc;
                    step();
                }
            }
        }
    }
    for(unsigned i=0;i<CLIENTS;i++) {
        uint8_t echo[4100];
        unsigned got=0;
        assert(!fcntl(fd[i],F_SETFL,O_NONBLOCK));
        for(;;) {
            assert(millis()-start<15000);
            step();
            ssize_t n=read(fd[i],echo+got,sizeof echo-got);
            if(n<0) { assert(errno==EAGAIN || errno==EWOULDBLOCK);continue; }
            if(!n) break;
            got+=n;
        }
        assert(got==sizeof data[i] && !memcmp(data[i],echo,got));
        close(fd[i]);
    }
    assert(!slirp_remove_hostfwd(bridge,0,local.sin_addr,ntohs(local.sin_port)));
    puts("PASS two native clients, listener close, simultaneous binary echo and FIN");
}
int main(void)
{
    alarm(45);
    listener=socket(AF_INET,SOCK_STREAM,0);
    assert(listener>=0);
    struct sockaddr_in local={.sin_family=AF_INET,.sin_addr.s_addr=htonl(0x7f000001U)};
    socklen_t len=sizeof local;
    assert(!bind(listener,(struct sockaddr *)&local,len));
    assert(!getsockname(listener,(struct sockaddr *)&local,&len));
    assert(!listen(listener,CLIENTS));
    SlirpConfig cfg={.version=6,.in_enabled=true,.disable_dns=true};
    cfg.vnetwork.s_addr=htonl(0x0a000200);cfg.vnetmask.s_addr=htonl(0xffffff00);
    cfg.vhost.s_addr=htonl(0x0a000202);cfg.vdhcp_start.s_addr=htonl(0x0a00020f);
    cfg.vnameserver.s_addr=htonl(0x0a000203);
    SlirpCb cb={.send_packet=enqueue,.clock_get_ns=ns,.guest_error=guest_error,
        .register_poll_socket=reg_socket,.unregister_poll_socket=reg_socket,.notify=noop};
    bridge=slirp_new(&cfg,&cb,NULL);assert(bridge);
    net.dev.entry=driver;net.millis=millis;net.mac[0]=2;net.mac[5]=1;
    net.mtu=1500;
    q9_net_start(&net);
    uint32_t started=millis();
    while(net.phase!=IDLE && net.phase!=OFFLINE && millis()-started<8000) step();
    assert(net.phase==IDLE && net.lease && net.iface.gateway==ntohl(cfg.vhost.s_addr));
    puts("PASS virtual Ethernet DHCP");
    pthread_t threads[CLIENTS];
    int id[CLIENTS];
    unsigned sent[CLIENTS]={0},got[CLIENTS]={0},done=0;
    for(unsigned i=0;i<CLIENTS;i++) {
        assert(!pthread_create(&threads[i],NULL,echo_worker,NULL));
        id[i]=q9_stream_connect(&net,net.iface.gateway,ntohs(local.sin_port),UINT32_MAX-1000+i);
        assert(id[i]>0);
        while(!q9_stream_status(&net,id[i])) step();
        assert(q9_stream_status(&net,id[i])==1);
    }
    while(done<CLIENTS) {
        step();
        for(unsigned i=0;i<CLIENTS;i++) {
            if(!id[i]) continue;
            uint8_t buf[Q9_TCP_LAN_MSS];
            if(sent[i]<TOTAL) {
                unsigned size=TOTAL-sent[i];
                if(size>sizeof buf) size=sizeof buf;
                for(unsigned j=0;j<size;j++) buf[j]=pattern(sent[i]+j,i);
                int n=q9_stream_write(&net,id[i],buf,size);
                assert(n>0 || n==Q9_STREAM_AGAIN);
                if(n>0) sent[i]+=n;
                if(sent[i]==TOTAL) assert(!q9_stream_shutdown(&net,id[i]));
            }
            int n=q9_stream_read(&net,id[i],buf,i?173:829);
            if(n==Q9_STREAM_AGAIN) continue;
            assert(n>=0);
            if(!n) {
                assert(got[i]==TOTAL && sent[i]==TOTAL);
                assert(!q9_stream_release(&net,id[i]));
                id[i]=0;done++;
            }
            for(int j=0;j<n;j++) assert(buf[j]==pattern(got[i]++,i));
        }
    }
    for(unsigned i=0;i<CLIENTS;i++) assert(!pthread_join(threads[i],NULL));
    assert(dropped);
    close(listener);
    inbound(local);
    slirp_cleanup(bridge);
    puts("PASS two concurrent 65539-byte streams, injected loss, byte-exact echo, half-close and EOF");
}
