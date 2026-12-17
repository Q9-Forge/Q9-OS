/* IPv4 conversions and the single-address BSD resolver over netd. */
#include "SPF/BSD/netdb.h"
#include "SPF/BSD/arpa/inet.h"
#include "q9query.h"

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
    static char text[16];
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
    static char text[254],*addresses[2],*aliases[1];
    static struct in_addr ip;
    static struct hostent result;
    unsigned n=0,numeric=1;
    if(!name || !*name) return NULL;
    while(name[n]) {
        if(n>=sizeof text-1) return NULL;
        if(name[n]!='.' && (name[n]<'0' || name[n]>'9')) numeric=0;
        text[n]=name[n];n++;
    }
    text[n]=0;
    if(numeric) {
        if(inet_pton(AF_INET,text,&ip)!=1) return NULL;
    } else {
        uint32_t resolved=0;
        if(q9_query(Q9_RESOLVE,&resolved,0,text,n,sizeof text)<0 || !resolved) return NULL;
        ip.s_addr=htonl(resolved);
    }
    addresses[0]=(char *)&ip;
    result=(struct hostent){text,aliases,AF_INET,4,addresses};
    return &result;
}
