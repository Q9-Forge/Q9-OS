/* One bounded UDP exchange. No resident task and no network driver dependencies. */
#include "q9help.h"
#include <netdb.h>
#include <sys/select.h>
#include <unistd.h>
#include "../common/sntp.h"
#define Q9_PUBLISH_LIMIT 16384
#include "startup_line.h"

static uint8_t replacement[Q9_PUBLISH_LIMIT];
static int synchronize(const char *host)
{
    struct hostent *h=gethostbyname(host);
    if(!h) { q9_putln(2,"SNTP lookup failed");return Q9_ERR_NOTRDY; }
    struct sockaddr_in peer={.sin_family=AF_INET,.sin_port=htons(123)},from;
    memcpy(&peer.sin_addr,h->h_addr,4);
    int fd=socket(AF_INET,SOCK_DGRAM,0);
    if(fd<0) return Q9_ERR_NOTRDY;
    uint8_t request[48]={0x23},reply[49];
    uint32_t start,ticks,now,end,utc;
    int rc=Q9_ERR_NOTRDY;
    if(q9_time(&start,&ticks)<0 || !(ticks>>16)) goto done;
    q9_be_put(request+40,4,start+SNTP_EPOCH);
    q9_be_put(request+44,4,(uint32_t)(((uint64_t)(ticks&65535)<<32)/(ticks>>16)));
    if(sendto(fd,request,sizeof request,MSG_DONTWAIT,(struct sockaddr *)&peer,sizeof peer)!=48) goto done;
    fd_set reads;
    FD_ZERO(&reads);FD_SET(fd,&reads);
    struct timeval timeout={3,0};
    if(select(fd+1,&reads,NULL,NULL,&timeout)!=1) goto done;
    socklen_t len=sizeof from;
    int n=recvfrom(fd,reply,sizeof reply,MSG_DONTWAIT,(struct sockaddr *)&from,&len);
    if(n!=48 || from.sin_addr.s_addr!=peer.sin_addr.s_addr || from.sin_port!=peer.sin_port ||
       q9_time(&now,&end)<0 || (end>>16)!=(ticks>>16) || now-start>4) goto done;
    unsigned ms=(now-start)*1000+1000*(end&65535)/(end>>16)-1000*(ticks&65535)/(ticks>>16);
    if(sntp_decode(reply,n,request+40,now,ms,&utc)) {
        q9_putln(2,"SNTP reply rejected");rc=Q9_ERR_PARAM;goto done;
    }
    rc=-q9_stime(utc);
    if(!rc) q9_putln(1,"UTC synchronized");
done:
    close(fd);
    if(rc==Q9_ERR_NOTRDY) q9_putln(2,"SNTP unavailable");
    return rc;
}

int32_t q9_main(void *state,const Q9X_ForkParam *fp)
{
    if (fp && q9_help_requested(fp->params, fp->param_size)) {
        q9_putln(1, "Usage: sntp [host|enable|disable]");
        return 0;
    }
    (void)state;
    if(!fp || (fp->param_size && !fp->params)) return Q9_ERR_PARAM;
    if(fp->owner) return Q9_ERR_PERMIT;
    char host[254];
    unsigned n=0;
    while(n<fp->param_size && fp->params[n] && fp->params[n]!='\r') {
        if(n>=sizeof host-1 || fp->params[n]<=' ') {
            q9_putln(2,"Usage: sntp [host|enable|disable]");return Q9_ERR_PARAM;
        }
        host[n]=fp->params[n];n++;
    }
    host[n]=0;
    int enable=q9_streq(host,"enable");
    if(enable || q9_streq(host,"disable")) {
        int changed;
        int rc=startup_line(enable,"sntp &\r",replacement,&changed);
        if(!rc) q9_putln(1,enable?"SNTP startup enabled":"SNTP startup disabled");
        return rc;
    }
    return synchronize(n?host:"time.google.com");
}
