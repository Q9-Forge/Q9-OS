#include "q9query_wait.h"
#include "../common/socket.h"
static int query(int fd,struct q9_net_job *j)
{
    int n=q9_write(fd,j,sizeof *j);
    if(n!=sizeof *j) return n<0?-n:Q9_ERR_NOTRDY;
    for(unsigned i=0;;i++) {
        n=q9_read(fd,j,sizeof *j);
        if(n!=sizeof *j) return n<0?-n:Q9_ERR_NOTRDY;
        if(j->owner==Q9_PING_DONE) return 0;
        if(!q9_query_wait(j->owner,i)) break;
    }
    return Q9_ERR_NOTRDY;
}
static int run(int fd,const char *args,unsigned n)
{
    struct q9_net_job j={0};
    while(n && (!args[n-1] || args[n-1]==13 || args[n-1]==' ')) n--;
    if(Q9A_COMMAND==-31 || Q9A_COMMAND==-32) {
        if(n) return Q9_ERR_PARAM;
        int rc=q9_power(Q9A_COMMAND==-31?5:6);
        if(rc || Q9A_COMMAND==-31) return rc<0?-rc:rc;
    }
    if(Q9A_COMMAND==-34) {
        if(n && (n!=2 || args[0]!='-' || args[1]!='s')) return Q9_ERR_PARAM;
        j.op=NET_STATS;
        int rc=query(fd,&j);
        if(rc) return rc;
        const struct q9_socket_stats *s=(void *)j.bytes;
        q9_puts(1,"Frames RX ");q9_putu32(1,q9_be_get(s->rx,4));
        q9_puts(1," TX ");q9_putu32(1,q9_be_get(s->tx,4));
        q9_puts(1," drops ");q9_putu32(1,q9_be_get(s->drops,4));
        q9_puts(1," retransmits ");q9_putu32(1,q9_be_get(s->retransmits,4));q9_putln(1,"");
        return 0;
    }
    if(n) {
        if(n>253) return Q9_ERR_PARAM;
        j.op=Q9_RESOLVE;j.length=n;
        for(unsigned i=0;i<n;i++) j.bytes[i]=args[i];
        int rc=query(fd,&j);
        if(rc) { q9_putln(2,"Host lookup failed");return rc; }
        if(Q9A_COMMAND==-35) { q9_putln(1,"DNS lookup succeeded");return 0; }
        j.op=Q9_ECHO_HOST;
    } else if(Q9A_COMMAND==-35) return Q9_ERR_PARAM;
    else j.op=Q9_GATEWAY;
    int rc=query(fd,&j);
    if(rc) { q9_putln(2,"Network unavailable or echo timed out");return rc; }
    if(Q9A_COMMAND==-32) q9_putln(1,"DHCP ACK, netip ready");
    q9_puts(1,n?"Host reply in ":"Gateway reply in ");q9_putu32(1,j.rtt);q9_putln(1," ms");
    return 0;
}
int32_t q9_main_native(const char *args,uint32_t n)
{
    int fd=q9_open("/net",Q9_UPDATE);
    if(fd<0) { q9_putln(2,"Cannot open /net");return -fd; }
    int rc=run(fd,args,n);
    q9_close(fd);
    return rc;
}
