/* Small command front ends share the installed q9ssh module and its RNG setup. */
#include "q9rt.h"
#include "q9help.h"
#include "q9io_abi.h"
#ifdef Q9_NATIVE_SSH
int32_t q9_main_native(const char *args,uint32_t n)
{
#else
int32_t q9_main(void *state,const Q9X_ForkParam *fp)
{
    (void)state;
    if(!fp) return Q9_ERR_PARAM;
    const char *args=fp->params;
    unsigned n=fp->param_size;
#endif
    if(q9_help_requested(args,n)) {
#ifdef Q9_COPY
        q9_putln(1,"Usage: scp source host:destination | scp host:source destination");
#else
        q9_putln(1,"Usage: ssh [-w] host");
#endif
        return 0;
    }
#ifdef Q9_COPY
    char line[512]="connect -c ";
    unsigned used=11;
#else
    char line[512]="connect -w ";
    unsigned used=8;
    uint32_t grid=0;
    if(!q9_getstat(1,Q9A_SS_WSIZE,&grid) && grid &&
       !(args && n>=3 && args[0]=='-' && args[1]=='w' && args[2]==' ')) used=11;
#endif
    if(!args && n) return Q9_ERR_PARAM;
    unsigned start=used;
    for(unsigned i=0;i<n && args[i] && args[i]!='\r';i++) {
        if(used>=sizeof line-1) return Q9_ERR_PARAM;
        line[used++]=args[i];
    }
    if(used==start) {
#ifdef Q9_COPY
        q9_putln(2,"Usage: scp source host:destination or scp host:source destination");
#else
        q9_putln(2,"Usage: ssh [-w] host");
#endif
        return Q9_ERR_PARAM;
    }
    line[used++]='\r';
    int pid=q9_fork_load("q9ssh",line,used,3);
    if(pid<0) return -pid;
    uint32_t status=0;
    int child=q9_wait(&status);
    return child==pid?(int)(status&255):Q9_ERR_NOTRDY;
}
