/* Read-only transport test. Never writes or executes received data. */
#include "q9help.h"
#include "fetch.h"
#include "update.h"
#include "../../../driver/system/bcm/ram_update.h"

#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <unistd.h>

static int udp_probe(uint32_t ip,uint8_t *data)
{
    struct sockaddr_in peer={.sin_family=AF_INET,.sin_port=htons(9000)};
    peer.sin_addr.s_addr=htonl(ip);
    int fd=socket(AF_INET,SOCK_DGRAM,0);
    if(fd<0) return -1;
    int n=-1;
    for(unsigned i=0;i<3;i++) {
        if(sendto(fd,"Q9CHECK1",8,0,(struct sockaddr *)&peer,sizeof peer)!=8) break;
        fd_set reads;
        FD_ZERO(&reads);FD_SET(fd,&reads);
        struct timeval timeout={2,0};
        if(select(fd+1,&reads,NULL,NULL,&timeout)!=1) continue;
        struct sockaddr_in from;
        socklen_t len=sizeof from;
        int count=recvfrom(fd,data,16,MSG_DONTWAIT,(struct sockaddr *)&from,&len);
        if(count>=0 && from.sin_addr.s_addr==peer.sin_addr.s_addr && from.sin_port==peer.sin_port) {
            n=count;
            break;
        }
    }
    close(fd);
    return n;
}

static int probe(unsigned kind,uint32_t ip)
{
    uint8_t data[16]="Q9CHECK1";
    int n=kind==Q9_DATAGRAM && ip?udp_probe(ip,data):q9_query(kind,&ip,9000,data,8,sizeof data);
    if(n!=8) return 0;
    for(unsigned i=0;i<8;i++) if(data[i]!="Q9READY1"[i]) return 0;
    return 1;
}

static int verify(uint32_t ip,uint8_t *b)
{
    uint32_t size,expected,crc=~0U;
    if(!fetch(ip,b,0,Q9_UPDATE_HEADER) || !q9_update_header(b+4,&size,&expected)) return 0;
    for(unsigned at=0;at<size;) {
        unsigned n=size-at;
        if(n>Q9_NET_CAP-4) n=Q9_NET_CAP-4;
        if(!fetch(ip,b,Q9_UPDATE_HEADER+at,n)) return 0;
        if(!at && update_le32(b+4)!=Q9_UPDATE_FIRST) return 0;
        crc=q9_crc32_update(crc,b+4,n);
        at+=n;
    }
    if(~crc!=expected) return 0;
    q9_puts(1,"Image CRC matched, ");
    q9_putu32(1,size);
    q9_putln(1," bytes. No installation.");
    return 1;
}
int32_t q9_main(void *state,const Q9X_ForkParam *fp)
{
    if (fp && q9_help_requested(fp->params, fp->param_size)) {
        q9_putln(1, "Usage: netcheck test-peer");
        return 0;
    }
    (void)state;
    uint8_t b[Q9_NET_CAP];
    unsigned n=0;
    uint32_t ip=0;
    if(!fp || (fp->param_size && !fp->params)) goto usage;
    while(n<fp->param_size && fp->params[n] && fp->params[n]!='\r') {
        if(n>=253 || fp->params[n]<=' ') goto usage;
        b[n]=fp->params[n];n++;
    }
#ifndef Q9_NETCHECK_SERIAL
    if(!n) goto usage;
#endif
    b[n]=0;
    struct in_addr addr;
    if(n && inet_pton(AF_INET,(char *)b,&addr)==1) ip=ntohl(addr.s_addr);
    else if(n) {
        if(q9_query(Q9_RESOLVE,&ip,0,b,n,sizeof b)<0) {
            q9_putln(2,"DNS failed");return Q9_ERR_NOTRDY;
        }
        q9_putln(1,"DNS reply");
    }
    if(!probe(Q9_DATAGRAM,ip)) { q9_putln(2,"UDP failed");return Q9_ERR_NOTRDY; }
    q9_putln(1,"UDP reply");
    if(!probe(Q9_STREAM,ip)) { q9_putln(2,"TCP failed");return Q9_ERR_NOTRDY; }
    q9_putln(1,"TCP reply");
    if(!verify(ip,b)) { q9_putln(2,"Image check failed");return Q9_ERR_NOTRDY; }
    return 0;
usage:
    q9_putln(2,"Usage: netcheck <test-peer>");
    return Q9_ERR_PARAM;
}
