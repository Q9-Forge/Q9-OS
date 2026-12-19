/* ARM32 guest, against the synthetic Ethernet peer. */
#include <sys/socket.h>
#include <sys/select.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <unistd.h>
#include <errno.h>
#include "q9rt.h"
#define CHECK(x) do { if(!(x)) { q9_putln(2,"BSD failed " #x);return Q9_ERR_NOTRDY; } } while(0)

static int ready(int fd,int read,int ms)
{
    fd_set s;
    FD_ZERO(&s);FD_SET(fd,&s);
    struct timeval t={ms/1000,ms%1000*1000};
    int rc=select(fd+1,read?&s:NULL,read?NULL:&s,NULL,&t);
    return rc<0 || FD_ISSET(fd,&s)!=(rc==1)?-1:rc;
}
int32_t q9_main(void *state,const Q9X_ForkParam *fp)
{
    (void)state;(void)fp;
    CHECK(!gethostbyname("300.1.2.3"));
    struct hostent *h=gethostbyname("peer.test");
    CHECK(h && h->h_length==4);
    struct sockaddr_in a={.sin_family=AF_INET,.sin_port=htons(9001)};
    memcpy(&a.sin_addr,h->h_addr,4);
    CHECK(a.sin_addr.s_addr==inet_addr("192.0.2.1"));
    CHECK(q9_streq(inet_ntoa(a.sin_addr),"192.0.2.1"));
    int udp=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    struct sockaddr_in local={.sin_family=AF_INET,.sin_port=htons(32123)};
    CHECK(udp>=0 && !bind(udp,(struct sockaddr *)&local,sizeof local));
    char msg[16];
    CHECK(recvfrom(udp,msg,8,MSG_DONTWAIT,NULL,NULL)<0 && errno==EAGAIN);
    a.sin_port=htons(9000);
    CHECK(sendto(udp,"Q9CHECK1",8,0,(struct sockaddr *)&a,sizeof a)==8);
    CHECK(ready(udp,1,2000)==1);
    socklen_t addrlen=sizeof local;
    CHECK(recvfrom(udp,msg,5,0,(struct sockaddr *)&local,&addrlen)==5);
    msg[5]=0;
    CHECK(q9_streq(msg,"Q9REA") && local.sin_port==a.sin_port &&
          local.sin_addr.s_addr==a.sin_addr.s_addr && !ready(udp,1,0));
    CHECK(!close(udp));
    a.sin_port=htons(9001);
    q9_putln(1,"UDP sockets verified");
    int fd=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    CHECK(fd>=0 && !connect(fd,(struct sockaddr *)&a,sizeof a));
    CHECK(ready(fd,0,1000)==1 && !ready(fd,1,0) && !ready(fd,1,40));
    char data[400];
    CHECK(recv(fd,data,sizeof data,MSG_DONTWAIT)<0 && errno==EAGAIN);
    CHECK(send(fd,"test",4,0)==4 && ready(fd,1,1000)==1);
    CHECK(recv(fd,data,2,0)==2 && data[0]=='t' && data[1]=='e');
    CHECK(recv(fd,data,2,0)==2 && data[0]=='s' && data[1]=='t');
    int listener=socket(AF_INET,SOCK_STREAM,0);
    a.sin_addr.s_addr=INADDR_ANY;a.sin_port=htons(19009);
    CHECK(listener>=0 && !bind(listener,(struct sockaddr *)&a,sizeof a));
    CHECK(!listen(listener,2) && !ready(listener,1,0));
    CHECK(!shutdown(fd,SHUT_WR) && ready(fd,1,2000)==1);
    CHECK(!recv(fd,data,1,0) && !close(fd));
    CHECK(ready(listener,1,2000)==1);
    socklen_t length=sizeof a;
    fd=accept(listener,(struct sockaddr *)&a,&length);
    CHECK(fd>=0 && length==sizeof a && ntohs(a.sin_port)==50001);
    CHECK(ntohl(a.sin_addr.s_addr)==0xc0000201U);
    CHECK(recv(fd,data,sizeof data,0)==389);
    CHECK(send(fd,data,389,0)==389 && !shutdown(fd,SHUT_WR));
    CHECK(!recv(fd,data,1,0));
    CHECK(!close(fd) && !close(listener));
    q9_putln(1,"BSD sockets verified");
    return 0;
}
