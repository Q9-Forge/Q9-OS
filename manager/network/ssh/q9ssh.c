/* One-shot or opt-in supervised SSH service. Each worker owns one PTY. */
#include "session.h"
#include "q9socket.h"
#include "q9pty.h"
#include "../paramblock/net_install.h"

static byte received[Q9_BOOT_LIMIT];
static int socket_fd,interactive,client_left;
static unsigned unit,io_error;
static byte io[440];
static int load(const char *name,byte *p,unsigned limit)
{
    int fd=q9_open(name,Q9_READ);
    if(fd<0) return 0;
    uint32_t n=0;
    int ok=!q9_getstat(fd,Q9A_SS_SIZE,&n) && n && n<=limit && q9_read(fd,p,n)==(int)n;
    return q9_close(fd) || !ok ? 0:(int)n;
}
int q9_seed(unsigned char *dst,unsigned n)
{
    /* Require an OS entropy device. No clock, MAC or constant fallback. */
    int fd=q9_open("/rng",Q9_READ);
    if(fd<0) return -1;
    char raw[32]={0};
    /* Library allocations can be outside the initial user data block. */
    int rc=n>sizeof io || q9_setopt(fd,raw)?-1:q9_read(fd,io,n);
    if(rc==(int)n) memcpy(dst,io,n);
    memset(io,0,sizeof io);
    return q9_close(fd) || rc!=(int)n ? -1:0;
}
static int commit(const char *name,const byte *data,unsigned n)
{
    for(unsigned i=0;i<COUNT(targets);i++) {
        const struct destination *d=&targets[i];
        unsigned len=q9_strlen(name);
        if(len==q9_strlen(d->leaf) && equal(name,d->leaf,len))
            return install_target(d,data,n,0);
    }
    return -1;
}
static int receive(WOLFSSH *ssh,void *p,word32 n,void *ctx)
{
    (void)ssh;(void)ctx;
    for(unsigned i=0;i<1500;i++) {
        int rc=q9_read(socket_fd,io,n>sizeof io?sizeof io:n);
        if(rc>0) { memcpy(p,io,rc);return rc; }
        if(rc!=-Q9_ERR_EAGAIN) { io_error=-rc;return WS_CBIO_ERR_CONN_CLOSE; }
        if(interactive) return WS_CBIO_ERR_WANT_READ;
        q9_sleep(2);
    }
    return WS_CBIO_ERR_TIMEOUT;
}
static int transmit(WOLFSSH *ssh,void *p,word32 n,void *ctx)
{
    (void)ssh;(void)ctx;
    if(n>sizeof io) n=sizeof io;
    memcpy(io,p,n);
    for(unsigned i=0;i<1500;i++) {
        int rc=q9_write(socket_fd,io,n);
        if(rc>0) return rc;
        if(rc!=-Q9_ERR_EAGAIN) { io_error=-rc;return WS_CBIO_ERR_CONN_CLOSE; }
        q9_sleep(2);
    }
    return WS_CBIO_ERR_TIMEOUT;
}
static int shell(WOLFSSH *ssh)
{
    int pid=0,master=q9_pty_shell(unit,&pid);
    if(master<0) { q9_putln(2,"SSH PTY unavailable");return -1; }
    interactive=1;
    byte in[256],out[256];
    int total=0,at=0,rc=-1;
    for(unsigned idle=0;idle<45000;idle++) {
        if(at==total) {
            int r=wolfSSH_stream_read(ssh,in,sizeof in);
            if(r>0) { total=r;at=0; }
            else if(wolfSSH_get_error(ssh)!=WS_WANT_READ) break;
        }
        if(at<total) {
            int r=q9_write(master,in+at,total-at);
            if(r>0) { at+=r;idle=0; }
            else if(r!=-Q9_ERR_EAGAIN) break;
        }
        int r=q9_read(master,out,sizeof out);
        if(r==-Q9_ERR_EOF) { rc=0;break; }
        if(r>0) {
            if(wolfSSH_stream_send(ssh,out,r)!=r) break;
            idle=0;
        } else if(r!=-Q9_ERR_EAGAIN) break;
        q9_sleep(2);
    }
    interactive=0;
    q9_close(master);
    if(rc && pid>0) {
        /* Closing the controller makes SCF return EOF. An idle shell
         * can exit normally. Its PID stays reserved until we reap it.
         * Still terminate a shell stuck waiting on another program. */
        client_left=io_error==Q9_ERR_EOF;
        q9_sleep(0x80000040U);
        (void)q9_send(pid,0);
    }
    return rc;
}
static int serve(int resident)
{
    byte host[1024],pub[512],probe[32];
    if(q9_seed(probe,sizeof probe)) {
        q9_putln(2,"SSH requires an entropy device");return Q9_ERR_NOTRDY;
    }
    struct q9_ssh_identity id={host,pub,load("/dd/SYS/sshhost.der",host,sizeof host),
        load("/dd/SYS/sshuser.bin",pub,sizeof pub)};
    if(!id.host_size || !id.authorized_size || wolfSSH_Init()) {
        q9_putln(2,"SSH identity unavailable");return Q9_ERR_NOTRDY;
    }
    WOLFSSH_CTX *ctx=q9_ssh_context(&id);
    memset(host,0,sizeof host);
    if(!ctx) { q9_putln(2,"SSH host key rejected");wolfSSH_Cleanup();return Q9_ERR_NOTRDY; }
    wolfSSH_SetIORecv(ctx,receive);
    wolfSSH_SetIOSend(ctx,transmit);
    int rc=Q9_ERR_NOTRDY;
    WOLFSSH *ssh=wolfSSH_new(ctx);
    struct q9_upload up={received,sizeof received,commit};
    if(ssh && !q9_ssh_session(ssh,&id,shell,&up)) {
        wolfSSH_stream_exit(ssh,0);
        rc=0;
    }
    if(resident && client_left) rc=0;
    if(rc && !resident) {
        q9_puts(2,"SSH session failed ");
        q9_putu32(2,ssh?-wolfSSH_get_error(ssh):0);
        q9_puts(2," IO ");q9_putu32(2,io_error);q9_putln(2,"");
    }
    if(ssh) wolfSSH_free(ssh);
    for(unsigned i=0;i<100;i++) {
        if(q9_shutdown(socket_fd)!=-Q9_ERR_EAGAIN) break;
        q9_sleep(2);
    }
    for(unsigned i=0;i<250;i++) {
        struct q9_socket_info info;
        if(!q9_getstat(socket_fd,Q9_SS_ENDPOINT,&info) && (info.flags&Q9_SOCK_FINISHED)) break;
        q9_sleep(2);
    }
    wolfSSH_CTX_free(ctx);wolfSSH_Cleanup();
    return rc;
}

static int listen_ssh(unsigned backlog)
{
    int fd=q9_socket(Q9_SOCK_STREAM);
    if(fd<0) return fd;
    for(int step=0;step<2;step++) {
        int rc;
        for(unsigned i=0;i<100;i++) {
            rc=step?q9_listen(fd,backlog):q9_bind(fd,0,2222);
            if(rc!=-Q9_ERR_EAGAIN) break;
            q9_sleep(2);
        }
        if(rc) { q9_close(fd);return rc; }
    }
    return fd;
}

static int session(int fd,int resident)
{
    for(unsigned i=0;resident || i<3000;i++) {
        socket_fd=q9_accept(fd);
        if(socket_fd!=-Q9_ERR_EAGAIN) break;
        q9_sleep(2);
    }
    q9_close(fd);
    if(socket_fd<0) return resident?0:Q9_ERR_NOTRDY;
    /* Reread authorization after accept, even for an already waiting worker. */
    int rc=serve(resident);
    q9_close(socket_fd);
    return rc;
}

static int supervise(void)
{
    /* A script may be inherited on path zero. Never pin it on FAT. */
    int announced=0;
    if(q9_close(0) || q9_dup(1)!=0) return Q9_ERR_BPNUM;
    for(;;) {
        int fd=listen_ssh(2);
        if(fd<0) { q9_sleep(100);continue; }
        if(fd!=3) { q9_close(fd);return Q9_ERR_BPNUM; }
        int pid[2]={0},lost=0;
        if(!announced) q9_putln(1,"SSH service ready");
        announced=1;
        while(!lost || pid[0] || pid[1]) {
            for(unsigned i=0;!lost && i<2;i++) if(!pid[i]) {
                int child=q9_fork("q9ssh",i?"worker1":"worker0",8,4);
                if(child>0) pid[i]=child;
            }
            if(!pid[0] && !pid[1]) { q9_sleep(100);continue; }
            uint32_t status=0;
            int child=q9_wait(&status);
            for(unsigned i=0;i<2;i++) if(child>0 && child==pid[i]) {
                pid[i]=0;
                /* The listener can disappear while the workers are
                 * serving clients. Refresh the backlog on this path
                 * before forking another worker. */
                int rc;
                do {
                    rc=q9_listen(fd,2);
                    if(rc==-Q9_ERR_EAGAIN) q9_sleep(2);
                } while(rc==-Q9_ERR_EAGAIN);
                if(rc<0) lost=1;
            }
            if(child<0 || status) q9_sleep(10);
        }
        q9_close(fd);
        q9_sleep(50);
    }
}

static int startup(int enable)
{
    static const struct destination d={"/dd","startup","/dd/startup",
        "/dd/startup.new","/dd/startup.old",0};
    static const char line[]="q9ssh daemon &\r";
    unsigned len=sizeof line-1;
    int old=read_installed(d.path);
    if(old<0) return -old;
    unsigned n=old,at=0;
    if(verify_buffer[n-1]!='\r' || n>sizeof received-len) return Q9_ERR_PARAM;
    while(at<n) {
        if(n-at>=len && equal(verify_buffer+at,line,len)) break;
        while(at<n && verify_buffer[at++]!='\r') {}
    }
    if((at<n)==enable) return 0;
    memcpy(received,verify_buffer,at);
    if(enable) {
        memcpy(received+n,line,len);
        n+=len;
    } else {
        n-=len;
        memcpy(received+at,verify_buffer+at+len,n-at);
    }
    int rc=publish_verified(&d,received,n,old);
    if(!rc) q9_putln(1,enable?"SSH startup enabled":"SSH startup disabled");
    return rc;
}

static int run(const char *arg,unsigned n)
{
    if(!n) {
        int fd=listen_ssh(1);
        if(fd<0) return -fd;
        q9_putln(1,"SSH ready for one connection");
        return session(fd,0);
    }
    if(n==6 && equal(arg,"daemon",6)) return supervise();
    if(n==7 && equal(arg,"worker",6) && (arg[6]=='0' || arg[6]=='1')) {
        unit=arg[6]-'0';
        return session(3,1);
    }
    return Q9_ERR_PARAM;
}

static int require(const char *name,const char *file,unsigned type,const void **head)
{
    int rc=q9_link(name,type,head);
    if(rc==-Q9_ERR_MNF) rc=q9_load_module(file,Q9_READ,head);
    return rc;
}
int32_t q9_main(void *state,const Q9X_ForkParam *fp)
{
    (void)state;
    if(!fp || fp->owner) return Q9_ERR_PERMIT;
    unsigned n=0;
    const char *arg=fp->params;
    if(!arg && fp->param_size) return Q9_ERR_PARAM;
    while(n<fp->param_size && arg[n] && arg[n]!='\r') n++;
    while(n && arg[n-1]==' ') n--;
    if(n==6 && equal(arg,"enable",6)) return startup(1);
    if(n==7 && equal(arg,"disable",7)) return startup(0);
    const void *driver=NULL,*descriptor=NULL;
    int rc=require(Q9_RNG_DRIVER,"/dd/MODULES/" Q9_RNG_DRIVER,0xe01,&driver);
    if(!rc) rc=require("rng","/dd/MODULES/rng",0xf00,&descriptor);
    int result=rc?-rc:run(arg,n);
    if(descriptor) q9_unlink(descriptor);
    if(driver) q9_unlink(driver);
    return result;
}
