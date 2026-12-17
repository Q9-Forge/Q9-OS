#include "packet.h"

static const uint8_t broadcast[6]={255,255,255,255,255,255};

static int receive(struct q9_net_service *s,uint8_t *f,unsigned cap)
{
    int n=q9a_driver_call(&s->dev,Q9D_READ,(uintptr_t)f,cap);
    if(n<0) return lost_frame(s,&s->read_errors);
    if((unsigned)n>cap) return -1;
    s->read_errors=0;
    if(n<14) return 0;
    s->rx++;
    if(memcmp(f,s->mac,6) && memcmp(f,broadcast,6)) return 0;
    return n;
}
static void udp_finish(uint8_t *ip,uint8_t *udp,unsigned n)
{
    wr16(udp+4,n);
    wr16(udp+6,0);
    unsigned sum=transport_sum(ip,udp,n);
    wr16(udp+6,sum?sum:65535);
}
static const uint8_t *udp_input(const uint8_t *f,unsigned n,unsigned from,unsigned to)
{
    unsigned h=ipv4(f,n,17);
    if(!h) return NULL;
    const uint8_t *ip=f+14,*udp=ip+h;
    unsigned len=rd16(udp+4);
    if(len<8 || len!=rd16(ip+2)-h || rd16(udp)!=from || rd16(udp+2)!=to ||
       (rd16(udp+6) && transport_sum(ip,udp,len))) return NULL;
    return udp;
}

static int dhcp_send(struct q9_net_service *s,int request)
{
    uint8_t f[342]={0},*ip=f+14,*udp=ip+20,*d=udp+8;
    int renew=request>=2;
    ethernet(f,request==2?s->server_mac:broadcast,s->mac,0x800);
    ip_header(ip,sizeof f-14,17,renew?s->iface.address:0,request==2?s->server:UINT32_MAX);
    wr16(udp,68);wr16(udp+2,67);
    d[0]=1;d[1]=1;d[2]=6;wr32(d+4,s->xid);
    if(renew) wr32(d+12,s->iface.address);
    else d[10]=128;
    memcpy(d+28,s->mac,6);wr32(d+236,0x63825363);
    uint8_t *o=d+240;
    *o++=53;*o++=1;*o++=request?3:1;
    *o++=61;*o++=7;*o++=1;memcpy(o,s->mac,6);o+=6;
    if(request==1) {
        *o++=50;*o++=4;wr32(o,s->iface.address);o+=4;
        *o++=54;*o++=4;wr32(o,s->server);o+=4;
    }
    *o++=55;*o++=4;*o++=1;*o++=3;*o++=6;*o++=51;*o=255;
    udp_finish(ip,udp,308);
    return transmit(s,f,sizeof f);
}
static int unicast(uint32_t v)
{
    return (v>>24) && (v>>24)!=127 && (v>>28)<14;
}
static int dhcp_reply(struct q9_net_service *s,const uint8_t *f,unsigned n,int request)
{
    const uint8_t *udp=udp_input(f,n,67,68);
    if(!udp || rd16(udp+4)<249) return 0;
    unsigned len=rd16(udp+4);
    const uint8_t *d=udp+8;
    if(d[0]!=2 || d[1]!=1 || d[2]!=6 || rd32(d+4)!=s->xid ||
       memcmp(d+28,s->mac,6) || rd32(d+236)!=0x63825363) return 0;
    uint32_t address=rd32(d+16),server=0,mask=0,router=0,dns=0,lease=0,t1=0,t2=0;
    unsigned type=0,ended=0;
    for(unsigned i=240;i<len-8;) {
        unsigned opt=d[i++];
        if(opt==255) { ended=1;break; }
        if(!opt) continue;
        if(i>=len-8) return 0;
        unsigned count=d[i++];
        if(count>len-8-i) return 0;
        if(opt==53 && count==1) type=d[i];
        if(opt==54 && count==4) server=rd32(d+i);
        if(opt==1 && count==4) mask=rd32(d+i);
        if(opt==3 && count>=4 && !(count&3)) router=rd32(d+i);
        if(opt==6 && count>=4 && !(count&3)) dns=rd32(d+i);
        if(opt==51 && count==4) lease=rd32(d+i);
        if(opt==58 && count==4) t1=rd32(d+i);
        if(opt==59 && count==4) t2=rd32(d+i);
        i+=count;
    }
    if(!ended || !unicast(server) || (request && request!=3 && server!=s->server)) return 0;
    if(request && type==6) return -2;
    if(type!=(request?5U:2U) || !unicast(address) ||
       (request && (address!=s->iface.address || !lease))) return 0;
    if(mask && (~mask&(~mask+1U))) return 0;
    if(request) {
        /* Some servers omit unchanged configuration at renewal. */
        if(request>=2) {
            if(!mask && s->iface.prefix) mask=UINT32_MAX<<(32-s->iface.prefix);
            if(!router) router=s->iface.gateway;
        }
        if(!mask) return 0;
        unsigned prefix=0;
        for(uint32_t bit=0x80000000;bit && (mask&bit);bit>>=1) prefix++;
        if(request>=2 && (prefix!=s->iface.prefix || router!=s->iface.gateway)) {
            q9_tcp_disconnect(s);
            s->phase=IDLE;
            s->result=-3;
        }
        s->iface.prefix=prefix;
        s->iface.gateway=router;
        if(unicast(dns)) s->dns=dns;
        s->lease=lease;
        s->clock=s->millis();
        s->age=s->renewing=0;
        if(!t1 || t1>=lease) t1=lease/2;
        if(t2<=t1 || t2>=lease) t2=lease-(lease/8);
        s->renew=s->retry=t1;
        s->rebind=t2;
        memcpy(s->server_mac,f+6,6);
    }
    s->iface.address=address;s->server=server;
    return 1;
}
static int arp(struct q9_net_service *s,const uint8_t *target,uint32_t address)
{
    uint8_t f[60]={0},*a=f+14;
    ethernet(f,target?target:broadcast,s->mac,0x806);
    wr16(a,1);wr16(a+2,0x800);a[4]=6;a[5]=4;wr16(a+6,target?2:1);
    memcpy(a+8,s->mac,6);wr32(a+14,s->iface.address);
    if(target) memcpy(a+18,target,6);
    wr32(a+24,address);
    return transmit(s,f,sizeof f);
}
static int arp_reply(struct q9_net_service *s,const uint8_t *f,unsigned n)
{
    const uint8_t *a=f+14;
    if(n<42 || rd16(f+12)!=0x806 || rd32(a)!=0x00010800 || rd16(a+4)!=0x0604 ||
       rd32(a+24)!=s->iface.address || !unicast(rd32(a+14)) ||
       (a[8]&1) || memcmp(a+8,f+6,6)) return 0;
    uint32_t sender=rd32(a+14);
    if(sender==s->iface.address || !s->iface.prefix ||
       (sender^s->iface.address)>>(32-s->iface.prefix)) return 0;
    if(rd16(a+6)==1) return arp(s,a+8,sender);
    if(s->phase!=RESOLVE || sender!=s->next_hop) return 0;
    if(rd16(a+6)!=2 || memcmp(a+18,s->mac,6)) return 0;
    memcpy(s->peer,a+8,6);
    return 1;
}
static int echo(struct q9_net_service *s,unsigned seq)
{
    uint8_t f[60]={0},*p=f+34;
    ethernet(f,s->peer,s->mac,0x800);
    ip_header(f+14,36,1,s->iface.address,s->iface.gateway);
    p[0]=8;wr16(p+4,s->xid);wr16(p+6,seq);
    wr32(p+8,s->xid);wr32(p+12,~s->xid);
    wr16(p+2,checksum(p,16,0));
    return transmit(s,f,sizeof f);
}
static int echoed(struct q9_net_service *s,const uint8_t *f,unsigned n,unsigned seq)
{
    unsigned h=ipv4(f,n,1);
    if(!h || rd16(f+16)!=h+16 || rd32(f+26)!=s->iface.gateway ||
       rd32(f+30)!=s->iface.address || memcmp(f+6,s->peer,6)) return 0;
    const uint8_t *p=f+14+h;
    return !rd16(p) && !checksum(p,16,0) && rd16(p+4)==(s->xid&65535) &&
           rd16(p+6)==(seq&65535) && rd32(p+8)==s->xid && rd32(p+12)==~s->xid;
}
static void offline(struct q9_net_service *s,int result)
{
    q9_tcp_disconnect(s);
    s->phase=OFFLINE;
    s->iface.link_up=0;
    s->iface.address=s->iface.gateway=s->dns=s->lease=0;
    s->result=result;
}
void q9_net_start(struct q9_net_service *s)
{
    q9_tcp_disconnect(s);
    /* No endpoint from a previous lease survives a restart. Keep the
     * handle generation so stale descriptors cannot alias new streams. */
    memset(s->streams,0,sizeof s->streams);
    s->iface=(struct q9_net_interface){.id=1,.link_up=1};
    s->xid=s->millis()^rd32(s->mac+2)^0x51394e54U;
    s->read_errors=s->write_errors=0;
    s->tx=s->rx=s->dns=s->lease=s->rtt=s->attempts=s->renewing=0;
    s->sequence=0;
    s->phase=DISCOVER;
    s->result=0;
}
static int resolve(struct q9_net_service *s,uint32_t dst)
{
    if(s->phase!=IDLE || !s->lease) return -1;
    struct q9_net_route r;
    if(!unicast(dst) || dst==s->iface.address || !s->iface.prefix ||
       q9_net_route4(&s->iface,1,dst,0,&r) || !unicast(r.next_hop)) return -3;
    uint32_t hostmask=s->iface.prefix==32?0:UINT32_MAX>>s->iface.prefix;
    if(hostmask>1 && (!(r.next_hop&hostmask) || (r.next_hop&hostmask)==hostmask)) return -3;
    s->target=dst;
    s->next_hop=r.next_hop;
    s->phase=RESOLVE;
    s->attempts=s->rtt=0;
    s->result=1;
    return 0;
}
int q9_net_ping(struct q9_net_service *s)
{
    int rc=resolve(s,s->iface.gateway);
    if(!rc) s->after_arp=ECHO;
    return rc;
}
int q9_net_udp_query(struct q9_net_service *s,uint32_t dst,uint16_t port,
                     const void *data,unsigned n)
{
    if(!port || n>sizeof s->data || (!data && n)) return -3;
    int rc=resolve(s,dst);
    if(rc) return rc;
    s->after_arp=DATAGRAM;
    s->remote_port=port;
    s->local_port=49152+((++s->sequence+s->xid)&16383);
    if(n) memcpy(s->data,data,n);
    s->length=n;
    return 0;
}
static int open_tcp(struct q9_net_service *s,struct q9_tcp *t,uint32_t dst,
                    uint16_t port,uint32_t isn)
{
    if(!port) return Q9_STREAM_BAD;
    int rc=resolve(s,dst);
    if(rc) return rc==-1?Q9_STREAM_AGAIN:Q9_STREAM_ROUTE;
    s->after_arp=STREAM;
    s->opening=t;
    memset(t,0,sizeof *t);
    t->phase=TCP_RESOLVING;
    t->seq=isn;t->remote=dst;t->remote_port=port;
    /* Avoid reusing an active or TIME_WAIT local port on counter wrap. */
    for(;;) {
        unsigned candidate=49152+((++s->sequence+s->xid)&16383);
        unsigned i=0;
        for(;i<Q9_TCP_SLOTS;i++) {
            const struct q9_tcp *other=&s->streams[i];
            if(other->phase!=TCP_UNUSED && other->phase!=TCP_DONE &&
               other->local_port==candidate) break;
        }
        if(i!=Q9_TCP_SLOTS) continue;
        for(i=0;i<Q9_TCP_LINGER;i++)
            if(s->linger[i].local_port==candidate) break;
        if(i==Q9_TCP_LINGER) { t->local_port=candidate;break; }
    }
    return 0;
}
int q9_stream_assign(struct q9_net_service *s,struct q9_tcp *t)
{
    s->generation=(s->generation+1)&0x0fffffffU;
    t->handle=1+(unsigned)(t-s->streams)+s->generation*Q9_TCP_SLOTS;
    return (int)t->handle;
}
int q9_stream_connect(struct q9_net_service *s,uint32_t dst,uint16_t port,uint32_t isn)
{
    if(!s->lease || s->phase==OFFLINE) return Q9_STREAM_ROUTE;
    for(unsigned i=0;i<Q9_TCP_SLOTS;i++) {
        struct q9_tcp *t=&s->streams[i];
        if(t->handle || (t->phase!=TCP_UNUSED && t->phase!=TCP_DONE &&
                         t->phase!=TCP_FAILED)) continue;
        int rc=open_tcp(s,t,dst,port,isn);
        if(rc) return rc;
        return q9_stream_assign(s,t);
    }
    return Q9_STREAM_FULL;
}
int q9_net_tcp_query(struct q9_net_service *s,uint32_t dst,uint16_t port,uint32_t isn,
                     const void *data,unsigned n)
{
    if(!n || n>Q9_TCP_MSS || !data) return -3;
    int rc=open_tcp(s,&s->tcp,dst,port,isn);
    if(rc) return rc;
    s->local_port=s->tcp.local_port;
    s->remote_port=port;
    s->length=0;
    s->tcp.tx.used=n;
    memcpy(s->tcp.tx.data,data,n);
    return 0;
}
static int datagram(struct q9_net_service *s)
{
    uint8_t f[494]={0},*ip=f+14,*udp=ip+20;
    ethernet(f,s->peer,s->mac,0x800);
    ip_header(ip,28+s->length,17,s->iface.address,s->target);
    wr16(udp,s->local_port);
    wr16(udp+2,s->remote_port);
    memcpy(udp+8,s->data,s->length);
    udp_finish(ip,udp,s->length+8);
    unsigned len=42+s->length;
    return transmit(s,f,len<60?60:len);
}
static int datagram_reply(struct q9_net_service *s,const uint8_t *f,unsigned n)
{
    const uint8_t *udp=udp_input(f,n,s->remote_port,s->local_port);
    if(!udp || !rd16(udp+6) || rd32(f+26)!=s->target || rd32(f+30)!=s->iface.address ||
       memcmp(f,s->mac,6) || memcmp(f+6,s->peer,6)) return 0;
    unsigned len=rd16(udp+4)-8;
    if(len>sizeof s->data) return 0;
    memcpy(s->data,udp+8,len);
    s->length=len;
    return 1;
}

/* Track seconds incrementally across millisecond timer wraps. */
static int maintain(struct q9_net_service *s,uint32_t now)
{
    if(!s->lease || s->lease==UINT32_MAX) return 0;
    uint32_t elapsed=(now-s->clock)/1000;
    s->clock+=elapsed*1000;
    if(elapsed>=s->lease-s->age) return -5;
    s->age+=elapsed;
    if(s->age<s->retry) return 0;
    if(!s->renewing) s->xid++;
    s->renewing=s->age<s->rebind?2:3;
    uint32_t limit=s->renewing==2?s->rebind:s->lease;
    unsigned delay=(limit-s->age)/2;
    if(delay<60) delay=60;
    s->retry=limit-s->age>delay?s->age+delay:limit;
    return dhcp_send(s,s->renewing);
}

void q9_net_step(struct q9_net_service *s)
{
    if(s->phase==OFFLINE) return;
    uint32_t now=s->millis();
    int rc=maintain(s,now);
    if(rc) { offline(s,rc);return; }
    if(s->lease && q9_tcp_poll(s,now)) { offline(s,-1);return; }
    if(s->phase!=IDLE && s->phase!=STREAM) {
        int dhcp=s->phase==DISCOVER || s->phase==REQUEST;
        unsigned wait=dhcp?2500U:1200U;
        if(!s->attempts || now-s->started>=wait) {
            if(s->attempts==3) {
                if(dhcp) offline(s,-4);
                else { q9_tcp_resolved(s,0);s->result=-4;s->phase=IDLE; }
                return;
            }
            s->attempts++;
            s->started=now;
            rc=dhcp?dhcp_send(s,s->phase==REQUEST):
               s->phase==RESOLVE?arp(s,0,s->next_hop):
               s->phase==DATAGRAM?datagram(s):echo(s,++s->sequence);
            if(rc) { offline(s,rc);return; }
        }
    }
    /* Bound work even when the interface is flooded. */
    uint8_t f[1536];
    for(unsigned i=0;i<8;i++) {
        int n=receive(s,f,sizeof f);
        if(n<0) { offline(s,-1);return; }
        if(!n) return;
        if(s->phase==DISCOVER || s->phase==REQUEST || s->renewing) {
            rc=dhcp_reply(s,f,n,s->renewing?s->renewing:(unsigned)(s->phase==REQUEST));
            if(rc<0) { offline(s,rc);return; }
            if(rc) {
                if(s->phase==DISCOVER || s->phase==REQUEST) {
                    s->phase=s->phase==DISCOVER?REQUEST:IDLE;
                    s->attempts=0;
                }
                return;
            }
        }
        if(!s->lease) continue;
        rc=arp_reply(s,f,n);
        if(rc<0) { offline(s,rc);return; }
        if(rc && s->phase==RESOLVE && s->attempts) {
            s->phase=s->after_arp;
            if(s->phase==STREAM) q9_tcp_resolved(s,1);
            s->attempts=0;
            return;
        }
        if(n>=34 && f[23]==6 && rd16(f+12)==0x800) {
            if(q9_tcp_input(s,f,n)) { offline(s,-1);return; }
            continue;
        }
        if(s->attempts && ((s->phase==ECHO && echoed(s,f,n,s->sequence)) ||
                           (s->phase==DATAGRAM && datagram_reply(s,f,n)))) {
            s->rtt=s->millis()-s->started;
            s->phase=IDLE;
            s->result=0;
            return;
        }
    }
}
