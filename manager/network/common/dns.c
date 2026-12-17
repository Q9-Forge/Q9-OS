#include "dns.h"
#include "packet.h"

static unsigned lower(unsigned c) {return c>='A' && c<='Z'?c+32:c;}
static unsigned encode(const char *name,uint8_t *out)
{
    unsigned n=0;
    while(*name) {
        if(n>=253) return 0;
        unsigned at=n++;
        while(*name && *name!='.') {
            unsigned c=lower((unsigned char)*name++);
            if(n>=254 || n-at>63 || !((c>='a' && c<='z') ||
               (c>='0' && c<='9') || (c=='-' && n>at+1))) return 0;
            out[n++]=c;
        }
        if(n==at+1 || out[n-1]=='-') return 0;
        out[at]=n-at-1;
        if(*name) name++;
    }
    if(!n) return 0;
    out[n++]=0;
    return n;
}
static int same(const struct q9_dns_name *a,const struct q9_dns_name *b)
{
    return a->size==b->size && !memcmp(a->wire,b->wire,a->size);
}

static int ipv4_literal(const char *text,uint32_t *address)
{
    uint32_t value=0;
    unsigned octet=0,digits=0,parts=0;
    for(unsigned i=0;;i++) {
        unsigned c=(unsigned char)text[i];
        if(c>='0' && c<='9') {
            if(++digits>3 || (digits>1 && !octet)) return 0;
            octet=octet*10+c-'0';
            if(octet>255) return 0;
        } else if(c=='.' || !c) {
            if(!digits || parts==4) return 0;
            value=(value<<8)|octet;
            parts++;octet=digits=0;
            if(!c) break;
        } else return 0;
    }
    if(parts!=4 || !(value>>24) || (value>>24)==127 || value>>28>=14) return 0;
    *address=value;
    return 1;
}

static int send_query(struct q9_net_service *s,struct q9_dns_query *q)
{
    uint8_t p[12+255+4]={0};
    const struct q9_dns_name *name=&q->chain[q->depth];
    unsigned n=name->size;
    while(q->server<Q9_DNS_SERVERS && s->dns[q->server]) {
        wr16(p,q->id);wr16(p+2,0x100);wr16(p+4,1);
        memcpy(p+12,name->wire,n);
        wr16(p+12+n,1);wr16(p+14+n,1);
        if(!q9_net_udp_query(s,s->dns[q->server],53,p,n+16)) {
            s->reply_limit=sizeof s->data;
            q->port=s->local_port;
            return 0;
        }
        q->server++;q->id++;
    }
    return -1;
}

int q9_dns_start(struct q9_net_service *s,struct q9_dns_query *q,const char *name,uint16_t id)
{
    if(!name || s->phase!=IDLE || !s->lease) return -1;
    memset(q,0,sizeof *q);
    q->id=id;q->ttl=3600;q->started=s->millis();q->generation=s->dns_generation;
    uint32_t literal;
    if(ipv4_literal(name,&literal)) {
        q->cached=literal;
        s->result=0;s->rtt=0;
        return 0;
    }
    if(!s->dns[0]) return -1;
    q->chain[0].size=encode(name,q->chain[0].wire);
    if(!q->chain[0].size) return -3;
    for(unsigned i=0;i<Q9_DNS_CACHE;i++) {
        struct q9_dns_record *r=&s->cache[i];
        if(q->started-r->started<r->lifetime && same(&r->name,&q->chain[0])) {
            q->cached=r->address;
            s->result=0;s->rtt=0;
            return 0;
        }
    }
    return send_query(s,q);
}

/* Follow only backward pointers. The caller consumes the original wire
 * length even when the suffix is compressed. */
static int expand(const uint8_t *p,unsigned n,unsigned *cursor,struct q9_dns_name *out)
{
    unsigned pos=*cursor,used=0,resume=0,jumps=0;
    while(pos<n) {
        unsigned c=p[pos++];
        if((c&192)==192) {
            if(pos>=n || ++jumps>16) return -1;
            unsigned target=(c&63)*256+p[pos];
            if(target<12 || target>=pos-1) return -1;
            if(!resume) resume=pos+1;
            pos=target;
            continue;
        }
        if(c>63 || c>n-pos || used+c>=255) return -1;
        out->wire[used++]=c;
        if(!c) {
            *cursor=resume?resume:pos;
            out->size=used;
            return 0;
        }
        while(c--) out->wire[used++]=lower(p[pos++]);
    }
    return -1;
}

enum result { FOUND, FOLLOW, NEGATIVE, RETRY };
static enum result parse(const struct q9_net_service *s,struct q9_dns_query *q,uint32_t *address)
{
    const uint8_t *p=s->data;
    unsigned n=s->length,pos=12;
    struct q9_dns_name owner;
    if(s->result || n<12 || n>sizeof s->data || s->remote_port!=53 ||
       s->local_port!=q->port || s->target!=s->dns[q->server] ||
       rd16(p)!=q->id || (rd16(p+2)&0xfa40)!=0x8000 || rd16(p+4)!=1 ||
       expand(p,n,&pos,&owner) || !same(&owner,&q->chain[q->depth]) ||
       n-pos<4 || rd32(p+pos)!=0x00010001) return RETRY;
    unsigned code=p[3]&15;
    if(code) return code==3?NEGATIVE:RETRY;
    unsigned first=pos+4,initial=q->depth;
    /* Rescan the bounded answer section so an A record may precede its
     * CNAME. Never trust unrelated answers or additional-section glue. */
    for(;;) {
        unsigned count=rd16(p+6),alias=0;
        uint32_t found=0;
        pos=first;
        while(count--) {
            if(expand(p,n,&pos,&owner) || n-pos<10) return RETRY;
            unsigned bytes=rd16(p+pos+8),type=rd16(p+pos);
            if(bytes>n-pos-10) return RETRY;
            if(rd16(p+pos+2)==1 && (type==1 || type==5) &&
               same(&owner,&q->chain[q->depth])) {
                uint32_t ttl=rd32(p+pos+4);
                if(ttl>0x7fffffffU) ttl=0;
                if(ttl<q->ttl) q->ttl=ttl;
                if(type==1) {
                    if(bytes!=4 || alias) return RETRY;
                    uint32_t ip=rd32(p+pos+10);
                    if(!(ip>>24) || (ip>>24)==127 || ip>>28>=14) return RETRY;
                    if(!found) found=ip;
                } else {
                    unsigned end=pos+10;
                    if(found || alias || q->depth==Q9_DNS_ALIASES) return RETRY;
                    struct q9_dns_name *next=&q->chain[q->depth+1];
                    if(expand(p,n,&end,next) || end!=pos+10+bytes || next->size<2) return RETRY;
                    for(unsigned i=0;i<=q->depth;i++) if(same(next,&q->chain[i])) return RETRY;
                    alias=1;
                }
            }
            pos+=10+bytes;
        }
        if(found) { *address=found;return FOUND; }
        if(!alias) return q->depth==initial?NEGATIVE:FOLLOW;
        q->depth++;
    }
}

int q9_dns_finish(struct q9_net_service *s,struct q9_dns_query *q,uint32_t *address)
{
    if(!address || s->phase!=IDLE || q->generation!=s->dns_generation ||
       q->server>=Q9_DNS_SERVERS) return -1;
    if(q->cached) { *address=q->cached;return 0; }
    unsigned depth=q->depth;
    uint32_t ttl=q->ttl;
    enum result result=parse(s,q,address);
    if(result==FOUND) {
        if(q->ttl && s->millis()-q->started<q->ttl*1000U) {
            struct q9_dns_record *r=&s->cache[s->cache_next++%Q9_DNS_CACHE];
            r->name=q->chain[0];r->address=*address;
            r->lifetime=q->ttl*1000U;r->started=q->started;
        }
        return 0;
    }
    if(result==NEGATIVE || s->millis()-q->started>=24000U) return -1;
    if(result==RETRY) {
        q->depth=depth;q->ttl=ttl;
        if(q->server+1>=Q9_DNS_SERVERS || !s->dns[q->server+1]) return -1;
        q->server++;
    }
    q->id++;
    return send_query(s,q)?-1:1;
}
