/* HTTP with optional verified TLS for public data. No credentials, redirects or replacement. */
#include "q9help.h"
#include <netdb.h>
#include <sys/select.h>
#include <unistd.h>
#include <errno.h>
#include "q9rt.h"
#include "q9io_abi.h"
#include "../common/http.h"

#ifdef Q9_TLS
#include "../tls/client.h"
#endif
struct transfer { int socket,file,secure; };
static int wait_for(int fd,int writing)
{
    fd_set f;
    FD_ZERO(&f);FD_SET(fd,&f);
    struct timeval timeout={15,0};
    return select(fd+1,writing?NULL:&f,writing?&f:NULL,NULL,&timeout)==1;
}
int transport_read(int fd,void *data,unsigned size)
{
    for(;;) {
        int rc=recv(fd,data,size,MSG_DONTWAIT);
        if(rc>=0 || errno!=EAGAIN) return rc;
        if(!wait_for(fd,0)) return -1;
    }
}
int transport_write(int fd,const void *data,unsigned size)
{
    for(;;) {
        int rc=send(fd,data,size,MSG_DONTWAIT);
        if(rc>=0 || errno!=EAGAIN) return rc;
        if(!wait_for(fd,1)) return -1;
    }
}
static int receive(void *ctx,uint8_t *data,unsigned size)
{
    struct transfer *t=ctx;
#ifdef Q9_TLS
    if(t->secure) return tls_recv(data,size);
#endif
    return transport_read(t->socket,data,size);
}
static void finish(struct transfer *t)
{
#ifdef Q9_TLS
    if(t->secure) tls_stop();
#endif
    shutdown(t->socket,SHUT_WR);
    close(t->socket);
}
static int save(void *ctx,const uint8_t *data,unsigned size)
{
    return q9_write(((struct transfer *)ctx)->file,data,size)==(int)size?0:-1;
}
static int request(struct transfer *t,const char *path,const char *authority)
{
    const char *parts[]={"GET ",path," HTTP/1.0\r\nHost: ",authority,
        "\r\nConnection: close\r\nAccept-Encoding: identity\r\n\r\n"};
    char buffer[1400];
    unsigned n=0;
    for(unsigned i=0;i<sizeof parts/sizeof parts[0];i++) {
        unsigned len=q9_strlen(parts[i]);
        if(len>sizeof buffer-n) return -1;
        memcpy(buffer+n,parts[i],len);n+=len;
    }
    for(unsigned at=0;at<n;) {
        int rc;
#ifdef Q9_TLS
        if(t->secure) rc=tls_send(buffer+at,n-at);
        else
#endif
        rc=transport_write(t->socket,buffer+at,n-at);
        if(rc<=0) return -1;
        at+=rc;
    }
    return 0;
}
int32_t q9_main(void *state,const Q9X_ForkParam *fp)
{
    if (fp && q9_help_requested(fp->params, fp->param_size)) {
        q9_putln(1, "Usage: wget [-O newfile] URL");
        return 0;
    }
    (void)state;
    char args[1024],authority[261],host[254];
    if(!fp || !fp->params) goto usage;
    unsigned n=0;
    while(n<fp->param_size && fp->params[n] && fp->params[n]!='\r') {
        unsigned c=(uint8_t)fp->params[n];
        if(n>=sizeof args-1 || c<32 || c>126) goto usage;
        args[n++]=c;
    }
    args[n]=0;
    char *url=args,*file=NULL;
    if(n>3 && args[0]=='-' && args[1]=='O' && args[2]==' ') {
        file=args+3;url=file;
        while(*url && *url!=' ') url++;
        if(url==file || !*url) goto usage;
        *url++=0;
    }
    unsigned secure=0;
#ifdef Q9_TLS
    if(q9_strlen(url)>=8 && url[4]=='s') secure=1;
#endif
    const char *scheme=secure?"https://":"http://";
    while(*scheme) if(*url++!=*scheme++) goto usage;
    char *p=url;
    n=0;
    while(*p && *p!='/' && *p!=':') {
        if(n>=sizeof host-1 || *p=='@' || *p==' ' || *p=='?' || *p=='#') goto usage;
        host[n++]=*p++;
    }
    if(!n) goto usage;
    host[n]=0;
    unsigned port=secure?443:80;
    if(*p==':') {
        p++;port=0;
        while(*p>='0' && *p<='9') {
            port=port*10+*p++-'0';
            if(port>65535) goto usage;
        }
        if(!port || (*p && *p!='/')) goto usage;
    }
    n=p-url;
    if(n>=sizeof authority) goto usage;
    memcpy(authority,url,n);authority[n]=0;
    const char *path=*p?p:"/";
    char *leaf=p;
    for(;*p;p++) {
        if(*p==' ' || *p=='#') goto usage;
        if(*p=='/') leaf=p+1;
    }
    if(!file) {
        file=*leaf?leaf:"index.html";
        for(const char *c=file;*c;c++)
            if(!((*c>='0' && *c<='9') || (*c>='a' && *c<='z') ||
                 (*c>='A' && *c<='Z') || *c=='_' || *c=='-' || *c=='.')) goto usage;
        if(*file=='.') goto usage;
    }
    struct hostent *h=gethostbyname(host);
    if(!h) { q9_putln(2,"Host lookup failed");return Q9_ERR_NOTRDY; }
    struct sockaddr_in a={.sin_family=AF_INET,.sin_port=htons(port)};
    memcpy(&a.sin_addr,h->h_addr,4);
    struct transfer t={-1,-1,0};
    /* A handshake timeout can outlive a stale flow. Retry with a new
     * local port only before sending TLS or HTTP or opening the file. */
    for(unsigned attempt=0;attempt<2;attempt++) {
        t.socket=socket(AF_INET,SOCK_STREAM,0);
        if(t.socket<0) break;
        if(!connect(t.socket,(struct sockaddr *)&a,sizeof a)) break;
        int reason=errno;
        close(t.socket);
        t.socket=-1;
        if(reason!=ENETDOWN) break;
    }
    if(t.socket<0) {
        q9_putln(2,"HTTP connection failed");return Q9_ERR_NOTRDY;
    }
#ifdef Q9_TLS
    if(secure) {
        int rc=tls_start(t.socket,host);
        if(rc) {
            close(t.socket);
            q9_putln(2,rc==-2?"Set the system clock to UTC first":
                       rc==-3?"Entropy device unavailable":"TLS verification or handshake failed");
            return Q9_ERR_NOTRDY;
        }
        t.secure=1;
    }
#endif
    if(request(&t,path,authority)) {
        finish(&t);q9_putln(2,"HTTP request failed");return Q9_ERR_NOTRDY;
    }
    int stdout_only=q9_streq(file,"-") && file==args+3;
    t.file=stdout_only?1:q9_create(file,Q9_WRITE|Q9A_MODE_EXCL,Q9A_PERM_DEFAULT);
    if(t.file<0) {
        finish(&t);q9_putln(2,"Cannot create new output file");return -t.file;
    }
    struct http_reader reader={.read=receive,.write=save,.context=&t};
    int failed=http_response(&reader);
    /* Connection: close asks the server to close first. A length-delimited
     * response may finish a packet before its FIN. Give that FIN a chance
     * to arrive so short downloads do not exhaust local TIME_WAIT slots.
     * Never wait indefinitely for a server that keeps the connection open. */
    if(!failed && !t.secure) {
        fd_set rd;
        FD_ZERO(&rd);FD_SET(t.socket,&rd);
        struct timeval grace={0,250000};
        (void)select(t.socket+1,&rd,NULL,NULL,&grace);
    }
    if(!stdout_only && q9_close(t.file)) failed=1;
    finish(&t);
    if(failed) {
        q9_putln(2,!stdout_only && q9_delete(file,Q9_WRITE)?"Download failed. Remove partial file":"Download failed");
        return Q9_ERR_NOTRDY;
    }
    if(stdout_only) return 0;
    q9_puts(1,"Saved ");q9_putu32(1,reader.total);q9_putln(1," bytes");
    return 0;
usage:
#ifdef Q9_TLS
    q9_putln(2,"Usage: wget [-O newfile] http[s]://host[:port]/path");
#else
    q9_putln(2,"Usage: wget [-O newfile] http://host[:port]/path");
#endif
    return Q9_ERR_PARAM;
}
