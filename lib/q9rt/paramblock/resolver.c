/* IPv4 conversions and the single-address BSD resolver over netd. */
#include "SPF/BSD/netdb.h"
#include "SPF/BSD/arpa/inet.h"
#ifdef Q9_RESOLVER_TRANSPORT
#include "q9rt.h"
#else
#include "q9query.h"
#endif
#ifdef Q9_BSD_STATE
#include Q9_BSD_STATE
#endif
#ifdef Q9_RESOLVER_TRANSPORT
extern int Q9_RESOLVER_TRANSPORT(const char *,unsigned,uint32_t *);
#endif

int inet_pton(int family,const char *name,void *dst)
{
    if(family!=AF_INET || !name || !dst) return -1;
    uint8_t bytes[4];
    for(unsigned i=0;i<4;i++) {
        unsigned n=0,digits=0;
        while(*name>='0' && *name<='9') {
            if(++digits>3 || (digits>1 && !n)) return 0;
            n=10*n+*name++-'0';
        }
        if(!digits || n>255 || *name++!=(i==3?0:'.')) return 0;
        bytes[i]=n;
    }
    memcpy(dst,bytes,4);
    return 1;
}
in_addr_t inet_addr(const char *name)
{
    struct in_addr a;
    return inet_pton(AF_INET,name,&a)==1?a.s_addr:INADDR_NONE;
}
char *inet_ntoa(struct in_addr a)
{
#ifdef Q9_BSD_STATE
    char *text=q9_bsd_state()->dotted;
#else
    static char text[16];
#endif
    char *p=text;
    for(unsigned i=0;i<4;i++) {
        unsigned n=a.bytes[i];
        if(i) *p++='.';
        if(n>=100) *p++='0'+n/100;
        if(n>=10) *p++='0'+n/10%10;
        *p++='0'+n%10;
    }
    *p=0;
    return text;
}
struct hostent *gethostbyname(const char *name)
{
#ifdef Q9_BSD_STATE
    struct q9_bsd_state *s=q9_bsd_state();
    char *text=s->name,**addresses=s->addresses,**aliases=s->aliases;
    struct in_addr *ip=&s->ip;
    struct hostent *result=&s->host;
#else
    static char text[254],*addresses[2],*aliases[1];
    static struct in_addr storage;
    static struct hostent entry;
    struct in_addr *ip=&storage;
    struct hostent *result=&entry;
#endif
    unsigned n=0,numeric=1;
    if(!name || !*name) return NULL;
    while(name[n]) {
        if(n>=253) return NULL;
        if(name[n]!='.' && (name[n]<'0' || name[n]>'9')) numeric=0;
        text[n]=name[n];n++;
    }
    text[n]=0;
    if(numeric) {
        if(inet_pton(AF_INET,text,ip)!=1) return NULL;
    } else {
        uint32_t resolved=0;
#ifdef Q9_RESOLVER_TRANSPORT
        if(Q9_RESOLVER_TRANSPORT(text,n,&resolved)<0 || !resolved) return NULL;
#else
        if(q9_query(Q9_RESOLVE,&resolved,0,text,n,254)<0 || !resolved) return NULL;
#endif
        ip->s_addr=htonl(resolved);
    }
    addresses[0]=(char *)ip;
    addresses[1]=aliases[0]=NULL;
    *result=(struct hostent){text,aliases,AF_INET,4,addresses};
    return result;
}
