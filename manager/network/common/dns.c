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
int q9_dns_start(struct q9_net_service *s,struct q9_dns_query *q,const char *name,uint16_t id)
{
    if(!s->dns || !name || s->phase!=IDLE) return -1;
    uint8_t p[12+255+4]={0};
    unsigned n=encode(name,q->name);
    if(!n) return -3;
    q->id=id;q->size=n;
    wr16(p,id);wr16(p+2,0x100);wr16(p+4,1);
    memcpy(p+12,q->name,n);
    wr16(p+12+n,1);wr16(p+14+n,1);
    int rc=q9_net_udp_query(s,s->dns,53,p,16+n);
    if(!rc) q->port=s->local_port;
    return rc;
}

/* Compare wire names without allocating expansions. A pointer must point
 * backwards into the message body. Bound both jumps and expanded bytes. */
static int match(const uint8_t *p,unsigned n,unsigned *cursor,const struct q9_dns_query *q)
{
    unsigned pos=*cursor,used=0,resume=0,jumps=0;
    int same=1;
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
        if(used>=q->size || q->name[used]!=c) same=0;
        used++;
        if(!c) {
            *cursor=resume?resume:pos;
            return same && used==q->size;
        }
        while(c--) {
            if(used>=q->size || q->name[used]!=lower(p[pos])) same=0;
            used++;pos++;
        }
    }
    return -1;
}

int q9_dns_finish(const struct q9_net_service *s,const struct q9_dns_query *q,uint32_t *address)
{
    const uint8_t *p=s->data;
    unsigned n=s->length,pos=12;
    if(!address || s->phase!=IDLE || s->result || n<12 || n>sizeof s->data ||
       s->remote_port!=53 || s->local_port!=q->port || s->target!=s->dns ||
       rd16(p)!=q->id || (rd16(p+2)&0xfa0f)!=0x8000 || rd16(p+4)!=1) return -1;
    if(match(p,n,&pos,q)!=1 || n-pos<4 || rd32(p+pos)!=0x00010001) return -1;
    pos+=4;
    unsigned count=rd16(p+6);
    uint32_t found=0;
    while(count--) {
        int owner=match(p,n,&pos,q);
        if(owner<0 || n-pos<10) return -1;
        unsigned bytes=rd16(p+pos+8);
        if(bytes>n-pos-10) return -1;
        if(owner && rd32(p+pos)==0x00010001 && bytes==4 && !found)
            found=rd32(p+pos+10);
        pos+=10+bytes;
    }
    if(!(found>>24) || (found>>24)==127 || (found>>28)>=14) return -1;
    *address=found;
    return 0;
}
