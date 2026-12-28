/* Explicit bench peer, same port for TCP and UDP. No listener on target. */
#include "q9socket.h"
#include "q9help.h"
#include <string.h>
#define CHECK(x) do { int result=(x); if(result<0) { q9_puts(2,"Socket stage "); q9_putu32(2,__LINE__); q9_putln(2,"");return -result; } } while(0)
int32_t q9_main(void *state,const Q9X_ForkParam *fp)
{
    (void)state;
    if(!fp || q9_help_requested(fp->params,fp->param_size)) {
        q9_putln(1,"Usage: sockprobe [IPv4 port]");return 0;
    }
    int fd=q9_socket(Q9_SOCK_CONTROL);
    CHECK(fd);
    struct q9_socket_stats stats;
    CHECK(q9_getstat(fd,Q9_SS_NETSTATS,&stats));
    int copy=q9_dup(fd);
    CHECK(copy);
    CHECK(q9_close(fd));
    struct q9_socket_info info;
    CHECK(q9_getstat(copy,Q9_SS_IFINFO,&info));
    CHECK(q9_close(copy));
    q9_putln(1,"Socket control OK");
    unsigned at=0,addr=0,port=0;
    if(!fp->param_size || !fp->params[0] || fp->params[0]=='\r')return 0;
    for(unsigned i=0;i<5;i++) {
        unsigned start=at,n=0;
        while(at<fp->param_size && fp->params[at]>='0' && fp->params[at]<='9') {
            n=n*10+fp->params[at++]-'0';
            if(n>(i==4?65535U:255U))return Q9_ERR_PARAM;
        }
        if(start==at)return Q9_ERR_PARAM;
        if(i==4) { port=n;break; }
        addr=addr*256+n;
        if(at>=fp->param_size || fp->params[at++]!=(i==3?' ':'.'))return Q9_ERR_PARAM;
    }
    if(!addr || !port)return Q9_ERR_PARAM;
    fd=q9_socket(Q9_SOCK_DGRAM);
    CHECK(fd);
    struct q9_datagram packet={0};
    q9_be_put(packet.address,4,addr);q9_be_put(packet.port,2,port);
    q9_be_put(packet.length,2,4);memcpy(packet.data,"Q9-U",4);
    int rc=-Q9_ERR_EAGAIN;
    for(unsigned i=0;i<250 && rc==-Q9_ERR_EAGAIN;i++) {
        rc=q9_setstat(fd,Q9_SS_SENDTO,&packet);
        q9_sleep(2);
    }
    CHECK(rc);
    memset(&packet,0,sizeof packet);
    for(unsigned i=0;i<250;i++) {
        rc=q9_getstat(fd,Q9_SS_RECVFROM,&packet);
        if(rc!=-Q9_ERR_EAGAIN)break;
        q9_sleep(2);
    }
    CHECK(rc);
    if(q9_be_get(packet.address,4)!=addr || q9_be_get(packet.port,2)!=port ||
       q9_be_get(packet.length,2)!=4 || memcmp(packet.data,"Q9-U",4))return Q9_ERR_PARAM;
    CHECK(q9_close(fd));
    q9_putln(1,"UDP echo OK");
    fd=q9_socket(Q9_SOCK_STREAM);
    CHECK(fd);
    CHECK(q9_connect(fd,addr,port));
    for(unsigned i=0;i<250;i++) {
        CHECK(q9_getstat(fd,Q9_SS_POLL,&info));
        if(info.flags&Q9_SOCK_WRITABLE)break;
        q9_sleep(2);
    }
    int sent=q9_write(fd,"Q9-T",4);
    CHECK(sent);
    if(sent!=4)return Q9_ERR_NOTRDY;
    unsigned got=0;
    for(unsigned i=0;i<250 && got<4;i++) {
        rc=q9_read(fd,packet.data+got,4-got);
        if(rc!=-Q9_ERR_EAGAIN) { CHECK(rc);got+=rc; }
        q9_sleep(2);
    }
    if(got!=4 || memcmp(packet.data,"Q9-T",4))return Q9_ERR_NOTRDY;
    CHECK(q9_shutdown(fd));
    CHECK(q9_close(fd));
    q9_putln(1,"TCP echo OK");
    return 0;
}
