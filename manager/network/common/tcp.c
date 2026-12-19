#include "packet.h"

/* The same TCP engine serves persistent streams and bounded queries.
 * The owner serializes calls. A peer that sends beyond the advertised window
 * gets a cumulative ACK. Streams retain reordered bytes within the receive window. */
static unsigned minimum(unsigned a,unsigned b) { return a<b?a:b; }
static void append(struct q9_tcp_queue *q,const uint8_t *p,unsigned n)
{
    unsigned at=(q->head+q->used)%Q9_TCP_BUFFER;
    unsigned first=minimum(n,Q9_TCP_BUFFER-at);
    memcpy(q->data+at,p,first);
    if(n>first) memcpy(q->data,p+first,n-first);
    q->used+=n;
}
static void peek(const struct q9_tcp_queue *q,uint8_t *p,unsigned n,unsigned offset)
{
    unsigned at=(q->head+offset)%Q9_TCP_BUFFER;
    unsigned first=minimum(n,Q9_TCP_BUFFER-at);
    memcpy(p,q->data+at,first);
    if(n>first) memcpy(p+first,q->data,n-first);
}
static void consume(struct q9_tcp_queue *q,unsigned n)
{
    q->head=(q->head+n)%Q9_TCP_BUFFER;
    q->used-=n;
}
static void fail(struct q9_tcp *t,int error)
{
    t->parent=0;
    t->error=error;
    t->phase=TCP_FAILED;
    t->flight=t->tx.used=t->rx.used=0;
}
static int closing(const struct q9_tcp *t)
{
    return t->phase==TCP_FIN_WAIT_1 || t->phase==TCP_CLOSING || t->phase==TCP_LAST_ACK;
}
static unsigned room(struct q9_net_service *s,struct q9_tcp *t)
{
    return t==&s->tcp ? Q9_TCP_MSS+1U-s->length : Q9_TCP_BUFFER-t->rx.used;
}
static int final_ack(struct q9_net_service *s,const struct q9_tcp_linger *l)
{
    uint8_t frame[60]={0},*ip=frame+14,*seg=ip+20;
    ethernet(frame,l->peer,s->mac,0x800);
    ip_header(ip,40,6,s->iface.address,l->remote);
    wr16(seg,l->local_port);wr16(seg+2,l->remote_port);
    wr32(seg+4,l->seq);wr32(seg+8,l->ack);
    seg[12]=0x50;seg[13]=TCP_ACK;
    wr16(seg+16,transport_sum(ip,seg,20));
    return transmit(s,frame,sizeof frame);
}
static void retire(struct q9_net_service *s,struct q9_tcp *t)
{
    /* If full, retain the original slot until space becomes available. */
    for(unsigned i=0;i<Q9_TCP_LINGER;i++) {
        struct q9_tcp_linger *l=&s->linger[i];
        if(l->local_port) continue;
        l->seq=t->seq;l->ack=t->ack;l->activity=t->activity;
        l->remote=t->remote;l->local_port=t->local_port;l->remote_port=t->remote_port;
        memcpy(l->peer,t->peer,6);
        t->phase=TCP_UNUSED;
        return;
    }
}
static unsigned local_mss(struct q9_net_service *s,struct q9_tcp *t)
{
    if(t==&s->tcp || !s->mtu) return Q9_TCP_MSS;
    return s->mtu>40?minimum(s->mtu-40,Q9_TCP_LAN_MSS):1;
}
/* Keep the full ring for scheduling gaps, but avoid inviting a burst
 * larger than a constrained interface can drain. This limits only the
 * advertised window. A segment already in flight still fits the ring. */
static unsigned advertised(struct q9_net_service *s,struct q9_tcp *t)
{
    unsigned free=room(s,t);
    if(!s->rx_burst || t==&s->tcp) return free;
    return minimum(free,s->rx_burst*local_mss(s,t));
}
static int emit_at(struct q9_net_service *s,struct q9_tcp *t,unsigned flags,unsigned bytes,unsigned offset)
{
    uint8_t frame[54+Q9_TCP_LAN_MSS]={0},*ip=frame+14,*seg=ip+20;
    unsigned len=20;
    ethernet(frame,t->peer,s->mac,0x800);
    wr16(seg,t->local_port);wr16(seg+2,t->remote_port);
    unsigned next=!(flags&(TCP_FIN|TCP_SYN)) && !bytes;
    wr32(seg+4,t->seq+(next?t->flight:offset));
    if(flags&TCP_ACK) wr32(seg+8,t->ack);
    seg[12]=0x50;seg[13]=flags;
    if(flags&TCP_SYN) {
        seg[12]=0x60;
        seg[20]=2;seg[21]=4;wr16(seg+22,local_mss(s,t));
        len+=4;
    } else if(bytes) {
        peek(&t->tx,seg+20,bytes,offset);
        len+=bytes;
    }
    wr16(seg+14,advertised(s,t));
    ip_header(ip,20+len,6,s->iface.address,t->remote);
    wr16(seg+16,transport_sum(ip,seg,len));
    t->update=0;
    return transmit(s,frame,len+34<60?60:len+34);
}
static int emit(struct q9_net_service *s,struct q9_tcp *t,unsigned flags,unsigned bytes)
{
    return emit_at(s,t,flags,bytes,0);
}
static int send_flight(struct q9_net_service *s,struct q9_tcp *t)
{
    if(t->phase==TCP_SYN_RCVD) return emit(s,t,TCP_SYN|TCP_ACK,0);
    if(t->phase==TCP_OPEN) return emit(s,t,TCP_SYN,0);
    if(closing(t)) return emit(s,t,TCP_ACK|TCP_FIN,0);
    return emit(s,t,TCP_ACK|TCP_PSH,minimum(t->flight,t->mss));
}
static int flush(struct q9_net_service *s,struct q9_tcp *t,uint32_t now)
{
    if(t->phase==TCP_ESTABLISHED || t->phase==TCP_CLOSE_WAIT) {
        /* One new segment per poll keeps other sockets responsive. */
        unsigned limit=minimum(t->tx.used,minimum(t->cwnd,t->window));
        if(!t->recover && !t->probing && limit>t->flight) {
            unsigned offset=t->flight,bytes=minimum(limit-offset,t->mss);
            if(!offset) { t->started=now;t->retries=0;t->sampling=1; }
            t->flight+=bytes;
            return emit_at(s,t,TCP_ACK|TCP_PSH,bytes,offset);
        }
        if(t->flight) return t->update?emit(s,t,TCP_ACK,0):0;
        if(!t->tx.used && t->shutdown && t->window) {
            t->phase=t->eof?TCP_LAST_ACK:TCP_FIN_WAIT_1;
            t->flight=1;
        } else if(!t->window && (t->tx.used || t->shutdown)) {
            if(!t->probing) { t->probing=1;t->started=now; }
            if(now-t->started>=1000U) {
                s->stats.probes++;
                t->started=now;
                if(t->tx.used) {
                    t->flight=1;
                    return send_flight(s,t);
                }
                /* Solicit a window update without sending FIN outside it. */
                t->seq--;
                int rc=emit(s,t,TCP_ACK,0);
                t->seq++;
                return rc;
            }
        }
        if(t->flight) {
            t->probing=0;t->started=now;t->retries=0;t->sampling=1;
            return send_flight(s,t);
        }
    }
    return t->update?emit(s,t,TCP_ACK,0):0;
}
static int options(struct q9_net_service *s,struct q9_tcp *t,const uint8_t *p,unsigned n)
{
    unsigned limit=local_mss(s,t),mss=minimum(limit,536);
    for(unsigned i=20;i<n;) {
        unsigned kind=p[i++];
        if(!kind) break;
        if(kind==1) continue;
        if(i>=n || p[i]<2 || p[i]>n-i+1) return 0;
        if(kind==2) {
            if(p[i]!=4 || !rd16(p+i+1)) return 0;
            mss=minimum(limit,rd16(p+i+1));
        }
        i+=p[i]-1;
    }
    t->mss=mss;
    t->threshold=Q9_TCP_BUFFER;
    t->cwnd=minimum(Q9_TCP_BUFFER,2*mss);
    return 1;
}
static int active(const struct q9_tcp *t)
{
    return t->phase>=TCP_OPEN && t->phase<=TCP_TIME_WAIT;
}
/* Milliseconds. Take at most one unambiguous sample per flight, using
 * the previous smoothed RTT to update variation before the mean. */
static void sample(struct q9_tcp *t,uint32_t now)
{
    if(!t->sampling) return;
    t->sampling=0;
    uint32_t elapsed=minimum(now-t->started,60000U);
    if(!elapsed) elapsed=1;
    if(!t->srtt) {
        t->srtt=elapsed;
        t->variance=elapsed/2;
    } else {
        uint32_t diff=t->srtt>elapsed?t->srtt-elapsed:elapsed-t->srtt;
        t->variance=(3*t->variance+diff)/4;
        t->srtt=(7*t->srtt+elapsed)/8;
    }
    t->rto=minimum(t->srtt+4*t->variance,60000U);
    if(t->rto<1000U) t->rto=1000U;
}
static struct q9_listener *listener(struct q9_net_service *s,unsigned id)
{
    if(id) for(unsigned i=0;i<Q9_LISTENERS;i++)
        if(s->listeners[i].id==id) return &s->listeners[i];
    return NULL;
}
int q9_stream_bind(struct q9_net_service *s,unsigned id,uint32_t addr,unsigned port,uint32_t peer)
{
    if(!id || !s->lease || (addr && addr!=s->iface.address) ||
       port<1024 || port>=49152 || listener(s,id)) return Q9_STREAM_BAD;
    struct q9_listener *slot=NULL;
    for(unsigned i=0;i<Q9_LISTENERS;i++) {
        struct q9_listener *l=&s->listeners[i];
        if(l->port==port) return Q9_STREAM_FULL;
        if(!l->id) slot=l;
    }
    if(!slot) return Q9_STREAM_FULL;
    *slot=(struct q9_listener){.id=id,.port=port,.peer=peer};
    return 0;
}
int q9_stream_listen(struct q9_net_service *s,unsigned id,unsigned backlog)
{
    struct q9_listener *l=listener(s,id);
    if(!l || !backlog || backlog>Q9_TCP_SLOTS) return Q9_STREAM_BAD;
    l->backlog=backlog;
    return 0;
}
static struct q9_tcp *pending_client(struct q9_net_service *s,unsigned id)
{
    struct q9_tcp *oldest=NULL;
    for(unsigned i=0;i<Q9_TCP_SLOTS;i++) {
        struct q9_tcp *t=&s->streams[i];
        if(t->parent!=id || (t->phase!=TCP_ESTABLISHED && t->phase!=TCP_CLOSE_WAIT)) continue;
        if(!oldest || (int32_t)(t->order-oldest->order)<0) oldest=t;
    }
    return oldest;
}
int q9_stream_pending(struct q9_net_service *s,unsigned id)
{
    struct q9_listener *l=listener(s,id);
    if(!l || !l->backlog) return Q9_STREAM_BAD;
    return pending_client(s,id)!=NULL;
}
int q9_stream_accept(struct q9_net_service *s,unsigned id)
{
    struct q9_listener *l=listener(s,id);
    if(!l || !l->backlog) return Q9_STREAM_BAD;
    struct q9_tcp *oldest=pending_client(s,id);
    if(!oldest) return Q9_STREAM_AGAIN;
    oldest->parent=0;
    return q9_stream_assign(s,oldest);
}
void q9_stream_unbind(struct q9_net_service *s,unsigned id)
{
    struct q9_listener *l=listener(s,id);
    if(!l) return;
    l->id=l->port=l->backlog=0;
    for(unsigned i=0;i<Q9_TCP_SLOTS;i++) {
        struct q9_tcp *t=&s->streams[i];
        if(t->parent==id) { t->parent=0;t->phase=TCP_UNUSED; }
    }
}
static int passive_open(struct q9_net_service *s,const uint8_t *f,const uint8_t *p,unsigned header)
{
    uint32_t remote=rd32(f+26);
    if(!rd16(p) || (f[6]&1) || !memcmp(f+6,s->mac,6) || !(remote>>24) ||
       remote>>24==127 || remote>>28>=14 || remote==s->iface.address) return 0;
    struct q9_listener *l=NULL;
    for(unsigned i=0;i<Q9_LISTENERS;i++)
        if(s->listeners[i].port==rd16(p+2)) l=&s->listeners[i];
    if(!l || !l->backlog || (l->peer && l->peer!=remote)) return 0;
    for(unsigned i=0;i<Q9_TCP_LINGER;i++) {
        const struct q9_tcp_linger *v=&s->linger[i];
        if(v->local_port==l->port && v->remote_port==rd16(p) && v->remote==remote) return 0;
    }
    unsigned pending=0;
    struct q9_tcp *t=NULL;
    for(unsigned i=0;i<Q9_TCP_SLOTS;i++) {
        struct q9_tcp *v=&s->streams[i];
        if(v->parent==l->id) pending++;
        if(!v->handle && !v->parent && !active(v) && v->phase!=TCP_RESOLVING && !t) t=v;
    }
    if(!t || pending>=l->backlog) { s->stats.drops++;return 0; }
    memset(t,0,sizeof *t);
    if(!options(s,t,p,header)) return 0;
    t->phase=TCP_SYN_RCVD;t->parent=l->id;
    t->remote=remote;t->local_port=l->port;t->remote_port=rd16(p);
    memcpy(t->peer,f+6,6);
    t->started=t->activity=s->millis();
    t->seq=t->started*250U+(++s->sequence)*65537U+s->xid;
    t->ack=rd32(p+4)+1;t->window=rd16(p+14);
    t->flight=t->sampling=1;t->rto=1000;
    return send_flight(s,t);
}
static void loss(struct q9_tcp *t,int timeout)
{
    unsigned half=t->flight/2;
    t->threshold=half>2U*t->mss?half:2U*t->mss;
    t->cwnd=timeout?t->mss:t->threshold;
    t->recover=t->flight;
    t->credit=t->duplicates=t->sampling=0;
}
static int tick(struct q9_net_service *s,struct q9_tcp *t,uint32_t now)
{
    if(!active(t)) return 0;
    if((t->parent || (t!=&s->tcp && !t->handle && t->shutdown && t->phase!=TCP_TIME_WAIT)) && now-t->activity>=30000U) { fail(t,Q9_STREAM_TIMEOUT);return 0; }
    if(t->phase==TCP_TIME_WAIT) {
        if(now-t->activity>=120000U) t->phase=TCP_DONE;
        else if(!t->handle) retire(s,t);
        return 0;
    }
    if((t->phase==TCP_FIN_WAIT_2 && now-t->activity>=60000U) ||
       (t==&s->tcp && t->phase!=TCP_OPEN && (!t->flight || t->probing) && now-t->activity>=7000U)) {
        fail(t,Q9_STREAM_TIMEOUT);return 0;
    }
    if(!t->flight && t->phase==TCP_OPEN) {
        t->flight=1;t->started=t->activity=now;t->rto=1000U;t->sampling=1;
        return send_flight(s,t);
    }
    unsigned timeout=minimum(t->rto<<t->retries,60000U);
    if(t->flight && now-t->started>=timeout) {
        t->sampling=0;
        if(!t->probing && t->retries==2) { fail(t,Q9_STREAM_TIMEOUT);return 0; }
        if(t->probing) s->stats.probes++;
        else {
            s->stats.retransmits++;
            if(t->phase==TCP_OPEN || t->phase==TCP_SYN_RCVD) s->stats.syn++;
            else if(closing(t)) s->stats.fin++;
            else s->stats.data++;
        }
        if(!t->probing && t->tx.used && t->phase>=TCP_ESTABLISHED) loss(t,1);
        if(t->retries<2) t->retries++;
        t->started=now;
        return send_flight(s,t);
    }
    return flush(s,t,now);
}
static void finish(struct q9_net_service *s)
{
    struct q9_tcp *t=&s->tcp;
    if(s->phase!=STREAM || (t->phase!=TCP_DONE && t->phase!=TCP_FAILED)) return;
    s->result=t->phase==TCP_DONE?0:t->error==Q9_STREAM_TIMEOUT?-4:-6;
    s->phase=IDLE;
}
int q9_tcp_poll(struct q9_net_service *s,uint32_t now)
{
    /* TIME_WAIT lives for two minutes. Scan at most once per second
     * instead of walking the whole table for every packet. */
    if(now-s->linger_sweep>=1000U) {
        s->linger_sweep=now;
        for(unsigned i=0;i<Q9_TCP_LINGER;i++) {
            struct q9_tcp_linger *l=&s->linger[i];
            if(l->local_port && now-l->activity>=120000U) l->local_port=0;
        }
    }
    if(s->phase==STREAM && tick(s,&s->tcp,now)) return -1;
    finish(s);
    for(unsigned i=0;i<Q9_TCP_SLOTS;i++)
        if(tick(s,&s->streams[i],now)) return -1;
    return 0;
}
void q9_tcp_disconnect(struct q9_net_service *s)
{
    for(unsigned i=0;i<Q9_TCP_SLOTS;i++) {
        struct q9_tcp *t=&s->streams[i];
        if(active(t) || t->phase==TCP_RESOLVING) fail(t,Q9_STREAM_ROUTE);
    }
    memset(s->listeners,0,sizeof s->listeners);
    memset(s->linger,0,sizeof s->linger);
    s->opening=NULL;
    s->tcp.phase=TCP_UNUSED;
}
void q9_tcp_resolved(struct q9_net_service *s,int success)
{
    struct q9_tcp *t=s->opening;
    s->opening=NULL;
    if(!t) return;
    if(!success) { fail(t,Q9_STREAM_TIMEOUT);return; }
    memcpy(t->peer,s->peer,6);
    t->phase=TCP_OPEN;
    if(t!=&s->tcp) { s->phase=IDLE;s->result=0; }
}
/* The ring tail is RCV.NXT. Application reads move head and reduce used
 * equally, so bytes above a gap stay in place. The advertised right edge
 * includes those bytes. Only contiguous data contributes to rx.used. */
static void receive_stream(struct q9_tcp *t,unsigned gap,const uint8_t *p,
                           unsigned n,unsigned *flags)
{
    struct q9_tcp_queue *q=&t->rx;
    unsigned space=Q9_TCP_BUFFER-q->used;
    if((*flags&TCP_FIN) && gap+n<space && !t->fin_distance)
        t->fin_distance=gap+n+1;
    *flags&=~TCP_FIN;
    if(t->fin_distance) space=t->fin_distance-1;
    if(gap>space) return;
    n=minimum(n,space-gap);
    if(!gap && !t->buffered) {
        append(q,p,n);
    } else {
        unsigned tail=(q->head+q->used)%Q9_TCP_BUFFER;
        for(unsigned i=0;i<n;i++) {
            unsigned at=(tail+gap+i)%Q9_TCP_BUFFER;
            unsigned mask=1U<<(at%8);
            if(t->pending[at/8]&mask) continue;
            t->pending[at/8]|=mask;
            q->data[at]=p[i];
            t->buffered++;
        }
        n=0;
        while(t->buffered && n<space) {
            unsigned at=(tail+n)%Q9_TCP_BUFFER;
            unsigned mask=1U<<(at%8);
            if(!(t->pending[at/8]&mask)) break;
            t->pending[at/8]&=~mask;
            t->buffered--;
            n++;
        }
        q->used+=n;
    }
    t->ack+=n;
    if(t->fin_distance) {
        t->fin_distance-=n;
        if(t->fin_distance==1) { *flags|=TCP_FIN;t->fin_distance=0; }
    }
}

static int accept_segment(struct q9_net_service *s,struct q9_tcp *t,
                          const uint8_t *p,unsigned header,unsigned bytes)
{
    uint32_t seq=rd32(p+4),ack=rd32(p+8),now=s->millis();
    unsigned flags=p[13];
    if(flags&TCP_RST) {
        if(t->phase==TCP_TIME_WAIT) return 0;
        if(t->phase==TCP_OPEN ? (t->flight && (flags&TCP_ACK) && ack==t->seq+1) : seq==t->ack)
            fail(t,Q9_STREAM_RESET);
        return 0;
    }
    if(t->phase==TCP_SYN_RCVD) {
        if((flags&0x3f)==TCP_SYN && seq+1==t->ack) {
            t->sampling=0;s->stats.retransmits++;s->stats.duplicate_syn++;
            return send_flight(s,t);
        }
        if(!(flags&TCP_ACK) || (flags&(TCP_SYN|32)) || seq!=t->ack || ack!=t->seq+1) return 0;
        sample(t,now);
        t->seq=ack;t->flight=t->retries=0;t->activity=now;
        t->phase=TCP_ESTABLISHED;t->order=++s->arrival;
    }
    if(!(flags&TCP_ACK) || (flags&32)) return 0;
    if(t->phase==TCP_OPEN) {
        if(!t->flight || !(flags&TCP_SYN) || (flags&TCP_FIN) || bytes ||
           ack!=t->seq+1 || !options(s,t,p,header)) return 0;
        sample(t,now);
        t->seq=ack;t->ack=seq+1;t->window=rd16(p+14);
        t->flight=t->retries=0;t->activity=now;
        t->phase=TCP_ESTABLISHED;t->update=1;
        return flush(s,t,now);
    }
    if(flags&TCP_SYN) return emit(s,t,TCP_ACK,0);
    /* Delayed data may acknowledge a previous flight. Ignore that ACK
     * and its stale window, but still accept the in-window payload. */
    uint32_t gap=seq-t->ack;
    int stale=t->seq-ack>0 && t->seq-ack<=UINT16_MAX;
    if(gap && gap<room(s,t) && t!=&s->tcp && !t->eof &&
       t->phase!=TCP_TIME_WAIT && (bytes || (flags&TCP_FIN)) &&
       (stale || ack-t->seq<=t->flight)) {
        receive_stream(t,gap,p+header,bytes,&flags);
        return emit(s,t,TCP_ACK,0);
    }
    if(seq!=t->ack) {
        /* Trim a retransmitted prefix, including across sequence wrap. */
        uint32_t skip=t->ack-seq;
        if(skip>bytes || (skip==bytes && !(flags&TCP_FIN))) {
            if((flags&TCP_FIN) && seq+bytes+1==t->ack) {
                if(t->phase==TCP_LAST_ACK) {
                    t->sampling=0;
                    s->stats.retransmits++;
                    s->stats.duplicate_fin++;
                    return send_flight(s,t);
                }
                if(t->phase==TCP_TIME_WAIT) t->activity=now;
            }
            return emit(s,t,TCP_ACK,0);
        }
        header+=skip;bytes-=skip;
    }
    if(t->phase==TCP_TIME_WAIT || (t->eof && (bytes || (flags&TCP_FIN))))
        return emit(s,t,TCP_ACK,0);
    int resend=0;
    uint32_t progress=stale?0:ack-t->seq;
    if(progress>t->flight) return emit(s,t,TCP_ACK,0);
    unsigned prior=t->window;
    if(!stale) t->window=rd16(p+14);
    if(progress) {
        sample(t,now);
        t->seq=ack;t->flight-=progress;t->retries=t->probing=0;
        t->started=t->activity=now;
        if(t->phase==TCP_LAST_ACK) { t->phase=TCP_DONE;return 0; }
        if(t->phase==TCP_CLOSING) { t->phase=TCP_TIME_WAIT;return 0; }
        if(t->phase==TCP_FIN_WAIT_1) t->phase=TCP_FIN_WAIT_2;
        else {
            consume(&t->tx,progress);
            t->duplicates=0;
            if(t->recover) {
                t->recover-=minimum(progress,t->recover);
                if(t->recover && t->window) resend=1;
            } else if(t->cwnd<t->threshold) {
                t->cwnd=minimum(Q9_TCP_BUFFER,t->cwnd+minimum(progress,t->mss));
            } else {
                t->credit+=progress;
                if(t->credit>=t->cwnd) {
                    t->credit-=t->cwnd;
                    t->cwnd=minimum(Q9_TCP_BUFFER,t->cwnd+t->mss);
                }
            }
        }
    } else if(t->probing && t->window) {
        t->probing=0;t->retries=0;
        if(t->flight) { t->started=now;resend=1; }
    }
    if(!stale && !progress && !bytes && flags==TCP_ACK && t->flight && t->tx.used &&
       !t->recover && !t->probing && prior==t->window && prior && ++t->duplicates==3) {
        loss(t,0);t->started=now;resend=1;
    }
    if(t!=&s->tcp && (bytes || (flags&TCP_FIN))) {
        uint32_t before=t->ack;
        receive_stream(t,0,p+header,bytes,&flags);
        t->update=1;
        if(t->ack!=before) t->activity=now;
    } else if(bytes) {
        if(s->length+bytes>Q9_TCP_MSS) { fail(t,Q9_STREAM_FULL);return 0; }
        memcpy(s->data+s->length,p+header,bytes);
        s->length+=bytes;
        t->ack+=bytes;t->update=1;t->activity=now;
    }
    if(flags&TCP_FIN) {
        t->eof=t->update=1;t->ack++;t->activity=now;
        if(t->phase==TCP_FIN_WAIT_1) t->phase=TCP_CLOSING;
        else if(t->phase==TCP_FIN_WAIT_2) t->phase=TCP_TIME_WAIT;
        else t->phase=TCP_CLOSE_WAIT;
        if(t==&s->tcp) t->shutdown=1;
    }
    if(resend) { s->stats.retransmits++;s->stats.fast++; }
    return resend?send_flight(s,t):flush(s,t,now);
}
int q9_tcp_input(struct q9_net_service *s,const uint8_t *f,unsigned n)
{
    unsigned h=ipv4(f,n,6);
    if(!h || rd32(f+30)!=s->iface.address || memcmp(f,s->mac,6)) return 0;
    const uint8_t *p=f+14+h;
    unsigned len=rd16(f+16)-h;
    if(len<20 || transport_sum(f+14,p,len)) { s->stats.drops++;return 0; }
    unsigned header=(p[12]>>4)*4;
    if(header<20 || header>len) return 0;
    if((p[13]&(TCP_ACK|TCP_FIN|TCP_RST|TCP_SYN))==(TCP_ACK|TCP_FIN)) {
        for(unsigned i=0;i<Q9_TCP_LINGER;i++) {
            struct q9_tcp_linger *l=&s->linger[i];
            if(l->local_port && rd16(p+2)==l->local_port && rd16(p)==l->remote_port &&
               rd32(f+26)==l->remote && !memcmp(f+6,l->peer,6) &&
               rd32(p+4)+(len-header)+1==l->ack) {
                l->activity=s->millis();
                return final_ack(s,l);
            }
        }
    }
    for(unsigned i=0;i<=Q9_TCP_SLOTS;i++) {
        struct q9_tcp *t=i==Q9_TCP_SLOTS?&s->tcp:&s->streams[i];
        if(!active(t) || rd32(f+26)!=t->remote || rd16(p)!=t->remote_port ||
           rd16(p+2)!=t->local_port) continue;
        if(memcmp(f+6,t->peer,6)) return 0;
        int rc=accept_segment(s,t,p,header,len-header);
        if(t==&s->tcp) finish(s);
        return rc;
    }
    if((p[13]&0x3f)==TCP_SYN && len==header) return passive_open(s,f,p,header);
    return 0;
}

static struct q9_tcp *lookup(struct q9_net_service *s,int handle)
{
    if(handle<=0) return NULL;
    for(unsigned i=0;i<Q9_TCP_SLOTS;i++)
        if(s->streams[i].handle==(uint32_t)handle) return &s->streams[i];
    return NULL;
}
int q9_stream_status(struct q9_net_service *s,int handle)
{
    struct q9_tcp *t=lookup(s,handle);
    if(!t) return Q9_STREAM_BAD;
    if(t->error) return t->error;
    return t->phase!=TCP_RESOLVING && t->phase!=TCP_OPEN;
}
int q9_stream_write(struct q9_net_service *s,int handle,const void *p,unsigned n)
{
    struct q9_tcp *t=lookup(s,handle);
    if(!t || (!p && n)) return Q9_STREAM_BAD;
    if(t->error) return t->error;
    if(t->shutdown) return Q9_STREAM_BAD;
    if(!n) return 0;
    n=minimum(n,Q9_TCP_BUFFER-t->tx.used);
    if(!n) return Q9_STREAM_AGAIN;
    append(&t->tx,p,n);
    return (int)n;
}
int q9_stream_read(struct q9_net_service *s,int handle,void *p,unsigned n)
{
    struct q9_tcp *t=lookup(s,handle);
    if(!t || (!p && n)) return Q9_STREAM_BAD;
    if(t->error) return t->error;
    if(!n) return 0;
    if(!t->rx.used) return t->eof?0:Q9_STREAM_AGAIN;
    n=minimum(n,t->rx.used);
    peek(&t->rx,p,n,0);
    unsigned prior=advertised(s,t);
    consume(&t->rx,n);
    if(!t->eof && advertised(s,t)>prior) t->update=1;
    return (int)n;
}
int q9_stream_shutdown(struct q9_net_service *s,int handle)
{
    struct q9_tcp *t=lookup(s,handle);
    if(!t) return Q9_STREAM_BAD;
    if(t->error) return t->error;
    t->shutdown=1;
    return 0;
}
int q9_stream_release(struct q9_net_service *s,int handle)
{
    struct q9_tcp *t=lookup(s,handle);
    if(!t) return Q9_STREAM_BAD;
    if(t==s->opening) { s->opening=NULL;s->phase=IDLE;s->result=-1; }
    t->handle=0;
    if(t->phase==TCP_TIME_WAIT) { retire(s,t);return 0; }
    if(t->phase==TCP_LAST_ACK || t->phase==TCP_CLOSING) return 0;
    /* A deliberate write shutdown must finish draining after last close. */
    if(t->shutdown && (t->phase==TCP_ESTABLISHED || t->phase==TCP_CLOSE_WAIT ||
                       t->phase==TCP_FIN_WAIT_1 || t->phase==TCP_FIN_WAIT_2)) return 0;
    int rc=0;
    if(active(t) && t->phase!=TCP_OPEN) rc=emit(s,t,TCP_RST|TCP_ACK,0);
    t->phase=TCP_UNUSED;
    return rc?Q9_STREAM_ROUTE:0;
}
