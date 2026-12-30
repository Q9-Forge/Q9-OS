#include "packet.h"

static const uint8_t broadcast[6]={255,255,255,255,255,255};

static int receive(struct q9_net_service *s,uint8_t *f,unsigned cap)
{
    int n=q9a_driver_call(&s->dev,Q9D_READ,(uintptr_t)f,cap);
    if(n<0) return lost_frame(s,&s->read_errors);
    if((unsigned)n>cap) return -1;
    s->read_errors=0;
    if(n<14) return 0;
    s->rx++;s->stats.rx++;s->stats.rx_bytes+=n;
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
    /* Raw Ethernet can receive a unicast offer or ACK before an address
     * is installed. Try that on retry, then fall back to broadcast. */
    else if(s->attempts!=2) d[10]=128;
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
static void invalidate_dns(struct q9_net_service *s)
{
    memset(s->cache,0,sizeof s->cache);
    s->cache_next=0;
    s->dns_generation++;
}
static int dhcp_reply(struct q9_net_service *s,const uint8_t *f,unsigned n,int request)
{
    const uint8_t *udp=udp_input(f,n,67,68);
    if(!udp || rd16(udp+4)<249) return 0;
    unsigned len=rd16(udp+4);
    const uint8_t *d=udp+8;
    if(d[0]!=2 || d[1]!=1 || d[2]!=6 || rd32(d+4)!=s->xid ||
       memcmp(d+28,s->mac,6) || rd32(d+236)!=0x63825363) return 0;
    uint32_t address=rd32(d+16),server=0,mask=0,router=0,lease=0,t1=0,t2=0;
    uint32_t dns[Q9_DNS_SERVERS]={0};
    unsigned type=0,ended=0,servers=0;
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
        if(opt==6 && !(count&3)) {
            for(unsigned j=0;j<count && servers<Q9_DNS_SERVERS;j+=4) {
                uint32_t ip=rd32(d+i+j);
                if(!unicast(ip) || ip==address) continue;
                unsigned k=0;
                while(k<servers && dns[k]!=ip) k++;
                if(k==servers) dns[servers++]=ip;
            }
        }
        if(opt==51 && count==4) lease=rd32(d+i);
        if(opt==58 && count==4) t1=rd32(d+i);
        if(opt==59 && count==4) t2=rd32(d+i);
        i+=count;
    }
    if(!ended || !unicast(server) || (request && request!=3 && server!=s->server)) return 0;
    if(request && type==6) return -2;
    if(type!=(request?5U:2U) || !unicast(address) ||
       (request && !lease)) return 0;
    if(mask && (~mask&(~mask+1U))) return 0;
    if(request) {
        /* Some servers omit unchanged configuration at renewal. */
        if(request>=2) {
            if(!mask && s->iface.prefix) mask=UINT32_MAX<<(32-s->iface.prefix);
            if(!router) router=s->iface.gateway;
        }
        if(!mask) return 0;
        /* Never keep using an old address after the server changes it.
         * Reacquire through netd so paths and cached routes are reset. */
        if(address!=s->iface.address) return request>=2?-5:0;
        unsigned prefix=0;
        for(uint32_t bit=0x80000000;bit && (mask&bit);bit>>=1) prefix++;
        if(request>=2 && (prefix!=s->iface.prefix || router!=s->iface.gateway)) {
            q9_tcp_disconnect(s);
            invalidate_dns(s);
            s->phase=IDLE;
            s->result=-3;
        }
        s->iface.prefix=prefix;
        s->iface.gateway=router;
        if(servers && memcmp(s->dns,dns,sizeof dns)) {
            memcpy(s->dns,dns,sizeof dns);
            invalidate_dns(s);
        }
        if(request==1) {
            if(s->stats.had_lease) s->stats.recoveries++;
            s->stats.had_lease=1;
        }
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
/* Lookups get as long as before, but in more and shorter attempts. */
enum { DHCP_WAIT=2500, REPLY_WAIT=1200, ARP_WAIT=600, TRIES=3, ARP_TRIES=6 };
enum { ARP_REQUEST=1, ARP_REPLY=2 };
static struct q9_neighbor *neighbor(struct q9_net_service *s,uint32_t address)
{
    for(unsigned i=0;i<Q9_ARP_SLOTS;i++)
        if(s->neighbors[i].address==address) return s->neighbors+i;
    return NULL;
}
/* Only validated ARP from the local subnet arrives here. Reuse the entry
 * of the station, then a free one, then the one unheard for longest. */
static void learn(struct q9_net_service *s,uint32_t address,const uint8_t *mac)
{
    uint32_t now=s->clock;
    struct q9_neighbor *slot=neighbor(s,address);
    if(!slot) slot=neighbor(s,0);
    if(!slot) {
        slot=s->neighbors;
        for(unsigned i=1;i<Q9_ARP_SLOTS;i++)
            if(now-s->neighbors[i].seen>now-slot->seen) slot=s->neighbors+i;
    }
    slot->address=address;slot->seen=now;
    memcpy(slot->mac,mac,6);
}
static int arp(struct q9_net_service *s,unsigned op,const uint8_t *target,uint32_t address)
{
    uint8_t f[60]={0},*a=f+14;
    ethernet(f,target?target:broadcast,s->mac,0x806);
    wr16(a,1);wr16(a+2,0x800);a[4]=6;a[5]=4;wr16(a+6,op);
    memcpy(a+8,s->mac,6);wr32(a+14,s->iface.address);
    if(target) memcpy(a+18,target,6);
    wr32(a+24,address);
    return transmit(s,f,sizeof f);
}
/* Access points repeat a lost unicast frame, but never a lost broadcast.
 * Ask a known station directly on odd attempts. Broadcasts in between
 * find one whose hardware address has changed. */
static int arp_ask(struct q9_net_service *s)
{
    const struct q9_neighbor *known=s->attempts&1?neighbor(s,s->next_hop):NULL;
    return arp(s,ARP_REQUEST,known?known->mac:NULL,s->next_hop);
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
    if(rd16(a+6)==ARP_REQUEST) {
        learn(s,sender,a+8);
        return arp(s,ARP_REPLY,a+8,sender);
    }
    if(s->phase!=RESOLVE || sender!=s->next_hop) return 0;
    if(rd16(a+6)!=ARP_REPLY || memcmp(a+18,s->mac,6)) return 0;
    learn(s,sender,a+8);
    memcpy(s->peer,a+8,6);
    return 1;
}
static int echo(struct q9_net_service *s,unsigned seq)
{
    uint8_t f[60]={0},*p=f+34;
    ethernet(f,s->peer,s->mac,0x800);
    ip_header(f+14,36,1,s->iface.address,s->target);
    p[0]=8;wr16(p+4,s->xid);wr16(p+6,seq);
    wr32(p+8,s->xid);wr32(p+12,~s->xid);
    wr16(p+2,checksum(p,16,0));
    return transmit(s,f,sizeof f);
}
static int echoed(struct q9_net_service *s,const uint8_t *f,unsigned n,unsigned seq)
{
    unsigned h=ipv4(f,n,1);
    if(!h || rd16(f+16)!=h+16 || rd32(f+26)!=s->target ||
       rd32(f+30)!=s->iface.address || memcmp(f+6,s->peer,6)) return 0;
    const uint8_t *p=f+14+h;
    if(rd16(p) || checksum(p,16,0) || rd16(p+4)!=(s->xid&65535) ||
       rd16(p+6)!=(seq&65535) || rd32(p+8)!=s->xid || rd32(p+12)!=~s->xid) return 0;
    s->hops=f[22];
    return 1;
}
/* Return a ping to our own address in the frame it came in. Stay silent on
 * broadcasts, so nobody can use us to flood, and on rare IP options. */
enum { ICMP_ECHO=8, IP_HEADER=20, FRAME_MIN=60, SHORT_MTU=480 };
static int echo_reply(struct q9_net_service *s,uint8_t *f,unsigned n)
{
    if(ipv4(f,n,1)!=IP_HEADER) return 0;
    uint8_t *ip=f+14,*p=ip+IP_HEADER;
    unsigned total=rd16(ip+2),len=total-IP_HEADER;
    uint32_t from=rd32(ip+12);
    if(rd16(p)!=ICMP_ECHO<<8 || total>(s->mtu?s->mtu:SHORT_MTU) || checksum(p,len,0) ||
       rd32(ip+16)!=s->iface.address || memcmp(f,s->mac,6) || (f[6]&1) ||
       !unicast(from) || from==s->iface.address) return 0;
    unsigned size=14+total;
    if(size<FRAME_MIN) { memset(f+size,0,FRAME_MIN-size);size=FRAME_MIN; }
    memset(ip,0,IP_HEADER);
    ethernet(f,f+6,s->mac,0x800);
    ip_header(ip,total,1,s->iface.address,from);
    wr32(p,0); /* type, code and checksum */
    wr16(p+2,checksum(p,len,0));
    return transmit(s,f,size)?-1:1;
}
static void offline(struct q9_net_service *s,int result)
{
    q9_tcp_disconnect(s);
    s->phase=OFFLINE;
    s->iface.link_up=0;
    s->iface.address=s->iface.gateway=s->lease=0;
    memset(s->dns,0,sizeof s->dns);
    invalidate_dns(s);
    s->result=result;
}
int q9_net_begin(struct q9_net_service *s,struct q9a_driver_instance dev,uint32_t (*millis)(void))
{
    s->dev=dev;
    s->millis=millis;
    int64_t mtu=q9a_driver_call(&s->dev,Q9D_NET_MTU,0,0);
    s->mtu=mtu>=480 && mtu<=1500?(unsigned)mtu:0;
    int64_t burst=q9a_driver_call(&s->dev,Q9D_NET_RX_BURST,0,0);
    s->rx_burst=burst>0 && burst<=Q9_TCP_BUFFER?(unsigned)burst:0;
    if(q9a_driver_call(&s->dev,Q9D_STATUS,(uintptr_t)s->mac,sizeof s->mac)) return -1;
    s->stats.monitor_link=q9a_driver_call(&s->dev,Q9D_CONNECTED,0,0)==1;
    q9_net_start(s);
    return 0;
}
/* Synchronous entry for boot environments without a polling worker. */
int q9_net_configure(struct q9_net_service *s,struct q9a_driver_instance dev,uint32_t (*millis)(void))
{
    int rc=q9_net_begin(s,dev,millis);
    if(rc) return rc;
    while(s->phase==DISCOVER || s->phase==REQUEST) q9_net_step(s);
    if(s->phase!=IDLE) return s->result ? s->result : -1;
    return 0;
}
void q9_net_start(struct q9_net_service *s)
{
    q9_tcp_disconnect(s);
    /* No endpoint from a previous lease survives a restart. Keep the
     * handle generation so stale descriptors cannot alias new streams. */
    memset(s->streams,0,sizeof s->streams);
    memset(s->udp,0,sizeof s->udp);
    memset(s->neighbors,0,sizeof s->neighbors);
    s->iface=(struct q9_net_interface){.id=1,.link_up=1};
    s->xid=s->millis()^rd32(s->mac+2)^0x51394e54U;
    s->stats.sample=s->millis();
    s->stats.rx_bytes=s->stats.tx_bytes=s->stats.rx_rate=s->stats.tx_rate=0;
    s->read_errors=s->write_errors=0;
    memset(s->dns,0,sizeof s->dns);
    invalidate_dns(s);
    s->tx=s->rx=s->lease=s->rtt=s->attempts=s->renewing=0;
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
    s->attempts=s->rtt=s->once=0;
    s->result=1;
    return 0;
}
int q9_net_ping(struct q9_net_service *s)
{
    return q9_net_echo(s,s->iface.gateway);
}
int q9_net_echo(struct q9_net_service *s,uint32_t dst)
{
    int rc=resolve(s,dst);
    if(!rc) s->after_arp=ECHO;
    return rc;
}
int q9_net_udp_query(struct q9_net_service *s,uint32_t dst,uint16_t port,
                     const void *data,unsigned n)
{
    if(!port || n>Q9_NET_CAP || (!data && n)) return -3;
    int rc=resolve(s,dst);
    if(rc) return rc;
    s->after_arp=DATAGRAM;
    s->reply_limit=Q9_NET_CAP;
    s->remote_port=port;
    s->local_port=49152+((++s->sequence+s->xid)&16383);
    if(n) memcpy(s->data,data,n);
    s->length=n;
    return 0;
}
/* Keep bound ports disjoint from the ephemeral DNS/query range. */
static struct q9_udp_path *udp_path(struct q9_net_service *s,unsigned owner)
{
    for(unsigned i=0;i<Q9_UDP_SLOTS;i++) if(s->udp[i].owner==owner) return s->udp+i;
    return NULL;
}
void q9_udp_close(struct q9_net_service *s,unsigned owner)
{
    struct q9_udp_path *p=udp_path(s,owner);
    if(p) memset(p,0,sizeof *p);
}
static int port_used(struct q9_net_service *s,unsigned port)
{
    for(unsigned i=0;i<Q9_UDP_SLOTS;i++) if(s->udp[i].port==port) return 1;
    return 0;
}
int q9_udp_bind(struct q9_net_service *s,unsigned owner,uint32_t addr,unsigned port)
{
    if(!owner || !s->lease || (addr && addr!=UINT32_MAX && addr!=s->iface.address) || udp_path(s,owner) ||
       (port && port<1024) || port>=49152) return Q9_STREAM_BAD;
    struct q9_udp_path *p=udp_path(s,0);
    if(!p || (port && port_used(s,port))) return Q9_STREAM_FULL;
    if(!port) {
        port=32768+((s->xid+(++s->sequence))&16383U);
        while(port_used(s,port)) port=32768+((port+1)&16383U);
    }
    p->owner=owner;p->port=port;p->broadcast_only=addr==UINT32_MAX;
    return 0;
}
int q9_udp_sending(const struct q9_net_service *s)
{
    return s->phase==UDP_SEND || (s->phase==RESOLVE && s->after_arp==UDP_SEND);
}
int q9_udp_send(struct q9_net_service *s,unsigned owner,uint32_t dst,unsigned port,
                const void *data,unsigned n)
{
    if(!port || port>65535 || n>Q9_NET_CAP || (!data && n)) return Q9_STREAM_BAD;
    if(!s->lease) return Q9_STREAM_ROUTE;
    if(s->phase!=IDLE) return Q9_STREAM_AGAIN;
    struct q9_udp_path *p=udp_path(s,owner);
    if(resolve(s,dst)) return Q9_STREAM_ROUTE;
    if(!p) {
        int rc=q9_udp_bind(s,owner,0,0);
        if(rc) { s->phase=IDLE;return rc; }
        p=udp_path(s,owner);
    }
    s->after_arp=UDP_SEND;
    s->local_port=p->port;s->remote_port=port;
    s->length=n;
    if(n) memcpy(s->data,data,n);
    return (int)n;
}
int q9_udp_poll(struct q9_net_service *s,unsigned owner)
{
    struct q9_udp_path *p=udp_path(s,owner);
    return (p && p->count?Q9_SOCK_READABLE:0) |
           (s->phase==IDLE && (p || udp_path(s,0))?Q9_SOCK_WRITABLE:0);
}
int q9_udp_recv(struct q9_net_service *s,unsigned owner,struct q9_udp_packet *out)
{
    struct q9_udp_path *p=udp_path(s,owner);
    if(!p || !p->count) return Q9_STREAM_AGAIN;
    *out=p->queue[p->head];
    p->head=(p->head+1)%Q9_UDP_DEPTH;
    p->count--;
    return out->size;
}
static void udp_deliver(struct q9_net_service *s,const uint8_t *f,unsigned n)
{
    unsigned h=ipv4(f,n,17);
    if(!h || !unicast(rd32(f+26))) return;
    /* Only explicit INADDR_BROADCAST binds receive local broadcasts. */
    uint32_t src=rd32(f+26),dst=rd32(f+30);
    int local=dst==UINT32_MAX;
    if(local) {
        if(!s->iface.prefix || s->iface.prefix>30 || memcmp(f,broadcast,6) ||
           src==s->iface.address || (f[6]&1)) return;
        uint32_t hosts=UINT32_MAX>>s->iface.prefix;
        if(((src^s->iface.address)&~hosts) || !(src&hosts) || (src&hosts)==hosts) return;
    } else if(dst!=s->iface.address || memcmp(f,s->mac,6)) return;
    const uint8_t *u=f+14+h;
    unsigned port=rd16(u+2);
    if(!rd16(u) || !udp_input(f,n,rd16(u),port)) return;
    unsigned len=rd16(u+4)-8;
    if(len>Q9_NET_CAP) return;
    for(unsigned i=0;i<Q9_UDP_SLOTS;i++) {
        struct q9_udp_path *p=s->udp+i;
        if(!p->owner || p->broadcast_only!=local || p->port!=port) continue;
        if(p->count==Q9_UDP_DEPTH) { s->stats.drops++;return; }
        struct q9_udp_packet *d=&p->queue[(p->head+p->count)%Q9_UDP_DEPTH];
        d->from=rd32(f+26);d->port=rd16(u);d->size=len;
        memcpy(d->bytes,u+8,len);
        p->count++;
        return;
    }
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
    int full=Q9_STREAM_FULL;
    for(unsigned i=0;i<Q9_TCP_SLOTS;i++) {
        struct q9_tcp *t=&s->streams[i];
        /* Last close can leave a FIN in flight. Let blocking connect
         * cover the 1 + 2 + 4 second FIN retry schedule plus one poll margin. */
        if(!t->handle && !t->parent && t->shutdown &&
           t->phase>=TCP_ESTABLISHED && t->phase<TCP_TIME_WAIT &&
           s->millis()-t->activity<8000U) full=Q9_STREAM_AGAIN;
        if(t->handle || (t->phase!=TCP_UNUSED && t->phase!=TCP_DONE &&
                         t->phase!=TCP_FAILED)) continue;
        int rc=open_tcp(s,t,dst,port,isn);
        if(rc) return rc;
        return q9_stream_assign(s,t);
    }
    return full;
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
    if(len>s->reply_limit || len>sizeof s->data) return 0;
    memcpy(s->data,udp+8,len);
    s->length=len;
    return 1;
}

/* Track seconds incrementally across millisecond timer wraps. */
static int maintain(struct q9_net_service *s,uint32_t now)
{
    uint32_t ms=now-s->stats.sample;
    if(ms>=1000) {
        s->stats.rx_rate=(uint32_t)((uint64_t)s->stats.rx_bytes*1000/ms);
        s->stats.tx_rate=(uint32_t)((uint64_t)s->stats.tx_bytes*1000/ms);
        s->stats.rx_bytes=s->stats.tx_bytes=0;
        s->stats.sample=now;
        if(s->lease && s->stats.monitor_link && q9a_driver_call(&s->dev,Q9D_CONNECTED,0,0)==0)
            return -1;
    }
    /* Retire entries even on an idle LAN, before the millisecond clock wraps. */
    for(unsigned i=0;i<Q9_DNS_CACHE;i++) {
        struct q9_dns_record *r=&s->cache[i];
        if(r->lifetime && now-r->started>=r->lifetime) r->lifetime=0;
    }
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
    if(s->phase==UDP_SEND) {
        /* Only ARP is retried. A queued datagram goes on the wire once. */
        if(datagram(s)) { offline(s,-1);return; }
        s->phase=IDLE;s->result=0;
    }
    if(s->phase!=IDLE && s->phase!=STREAM) {
        int dhcp=s->phase==DISCOVER || s->phase==REQUEST;
        int lookup=s->phase==RESOLVE;
        unsigned wait=dhcp?DHCP_WAIT:lookup?ARP_WAIT:REPLY_WAIT;
        if(!s->attempts || now-s->started>=wait) {
            if(s->attempts==(lookup?ARP_TRIES:s->phase==ECHO && s->once?1:TRIES)) {
                if(dhcp) offline(s,-4);
                else { q9_tcp_resolved(s,0);s->result=-4;s->phase=IDLE; }
                return;
            }
            s->attempts++;
            s->started=now;
            rc=dhcp?dhcp_send(s,s->phase==REQUEST):
               lookup?arp_ask(s):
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
        if(n>=42 && f[23]==17 && rd16(f+12)==0x800) udp_deliver(s,f,n);
        rc=echo_reply(s,f,n);
        if(rc<0) { offline(s,rc);return; }
        if(rc) continue;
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
