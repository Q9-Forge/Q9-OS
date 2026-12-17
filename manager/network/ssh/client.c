#include "client.h"
#include <wolfssh/ssh.h>
#include <wolfssl/wolfcrypt/coding.h>
#include <wolfssl/wolfcrypt/hash.h>
#include "q9socket.h"
#include "q9rt.h"
#include "q9scf_options.h"
extern int q9_seed(unsigned char *,unsigned);

static int equaln(const char *a,const char *b,unsigned n)
{
    for(unsigned i=0;i<n;i++) if((byte)a[i]!=(byte)b[i]) return 0;
    return 1;
}
static unsigned textlen(const char *s)
{
    unsigned n=0;
    while(s[n]) n++;
    return n;
}
static int fd;
static int io_recv(WOLFSSH *ssh,void *data,word32 size,void *ctx)
{
    (void)ssh;(void)ctx;
    int n=q9_read(fd,data,size);
    if(n==-Q9_ERR_EAGAIN) return WS_CBIO_ERR_WANT_READ;
    return n<=0?WS_CBIO_ERR_CONN_CLOSE:n;
}
static int io_send(WOLFSSH *ssh,void *data,word32 size,void *ctx)
{
    (void)ssh;(void)ctx;
    int n=q9_write(fd,data,size);
    if(n==-Q9_ERR_EAGAIN) return WS_CBIO_ERR_WANT_WRITE;
    return n<=0?WS_CBIO_ERR_CONN_CLOSE:n;
}

static int fingerprint(const byte *key,word32 size,void *expected)
{
    const char *want=expected;
    byte hash[32],encoded[48];
    word32 n=sizeof encoded;
    if(!want || !equaln(want,"SHA256:",7) || wc_Sha256Hash(key,size,hash) ||
       Base64_Encode_NoNl(hash,sizeof hash,encoded,&n) || n!=44) return -1;
    /* OpenSSH omits base64 padding from displayed SHA-256 fingerprints. */
    if(encoded[43]!='=') return -1;
    encoded[43]=0;
    int ok=textlen(want+7)==43 && equaln(want+7,(char *)encoded,43);
    memset(hash,0,sizeof hash);memset(encoded,0,sizeof encoded);
    return ok?0:-1;
}

static char password[128];
static int ask_password(void)
{
    struct q9a_scf_path_options saved,raw;
    if(q9_getopt(0,(char *)&saved)) return -1;
    raw=saved;
    raw.pd_echo=0;
    if(q9_setopt(0,(char *)&raw)) return -1;
    q9_puts(1,"Password: ");
    unsigned used=0;
    for(;;) {
        byte ch;
        int n=q9_readkey(0,&ch,1);
        if(n<=0) { q9_setopt(0,(char *)&saved);return -1; }
        if(ch=='\r' || ch=='\n') break;
        if(ch==3 || ch==27) { q9_setopt(0,(char *)&saved);return -1; }
        if((ch==8 || ch==127) && used) { password[--used]=0;continue; }
        if(ch>=32 && ch<127 && used+1<sizeof password) password[used++]=(char)ch;
    }
    password[used]=0;
    q9_setopt(0,(char *)&saved);
    q9_putln(1,"");
    return used?0:-1;
}
static int user_auth(byte type,WS_UserAuthData *data,void *ctx)
{
    (void)ctx;
    if(type!=WOLFSSH_USERAUTH_PASSWORD || ask_password())
        return WOLFSSH_USERAUTH_FAILURE;
    data->sf.password.password=(byte *)password;
    data->sf.password.passwordSz=(word32)strlen(password);
    return WOLFSSH_USERAUTH_SUCCESS;
}
static int user_auth_types(WOLFSSH *ssh,void *ctx)
{
    (void)ssh;(void)ctx;
    return WOLFSSH_USERAUTH_PASSWORD;
}

static int ipv4(const char *s,unsigned n,uint32_t *out)
{
    uint32_t value=0;
    unsigned octets=0,digits=0,part=0;
    for(unsigned i=0;i<=n;i++) {
        char c=i<n?s[i]:'.';
        if(c>='0' && c<='9') {
            if(++digits>3) return -1;
            part=part*10+(unsigned)(c-'0');
            if(part>255) return -1;
        } else if(c=='.' && digits) {
            value=(value<<8)|part;octets++;digits=part=0;
        } else return -1;
    }
    if(octets!=4) return -1;
    *out=value;return 0;
}
static int number(const char *s,unsigned n,unsigned *out)
{
    unsigned v=0;
    if(!n) return -1;
    for(unsigned i=0;i<n;i++) {
        if(s[i]<'0' || s[i]>'9' || v>6553) return -1;
        v=v*10+(unsigned)(s[i]-'0');
    }
    if(!v || v>65535) return -1;
    *out=v;return 0;
}
static int terminal(WOLFSSH *ssh)
{
    struct q9a_scf_path_options saved,raw;
    if(q9_getopt(0,(char *)&saved)) return -1;
    raw=saved;raw.pd_echo=0;
    if(q9_setopt(0,(char *)&raw)) return -1;
    byte out[256],pending=0;
    int have_pending=0;
    int rc=0;
    for(unsigned tick=0;tick<360000;tick++) {
        int n=wolfSSH_stream_read(ssh,out,sizeof out);
        if(n>0) {
            int sent=0;
            while(sent<n) {
                int wrote=q9_write(1,out+sent,n-sent);
                if(wrote<=0) { rc=-1;break; }
                sent+=wrote;
            }
            if(rc) break;
        } else {
            int err=wolfSSH_get_error(ssh);
            if(err==WS_EOF || err==WS_CHANNEL_CLOSED) { rc=0;break; }
            if(err!=WS_WANT_READ && err!=WS_WANT_WRITE && err!=WS_CHAN_RXD) { rc=-1;break; }
        }
        byte ch;
        if(!have_pending && q9_ready(0)>0) {
            n=q9_readkey(0,&ch,1);
            if(n>0) {
                if(ch==3) { rc=0;break; }
                pending=ch;have_pending=1;
            } else if(n<0 && n!=-Q9_ERR_EAGAIN) { rc=-1;break; }
        }
        if(have_pending) {
            n=wolfSSH_stream_send(ssh,&pending,1);
            if(n==1) have_pending=0;
            else if(n<=0) {
                int err=wolfSSH_get_error(ssh);
                if(err!=WS_WANT_WRITE && err!=WS_WANT_READ && err!=WS_CHAN_RXD) { rc=-1;break; }
            }
        }
        if(q9_sleep(1)<0) { rc=-1;break; }
    }
    q9_setopt(0,(char *)&saved);
    q9_putln(1,"");
    memset(out,0,sizeof out);
    return rc;
}

/* Syntax: connect IPv4 port user SHA256:<OpenSSH host-key fingerprint> */
int q9_ssh_client(const char *args,unsigned length)
{
    const char *v[4];unsigned z[4],count=0,at=0;
    while(at<length && count<4) {
        while(at<length && args[at]==' ') at++;
        if(at==length) break;
        v[count]=args+at;
        while(at<length && args[at]!=' ') at++;
        z[count]=(unsigned)(args+at-v[count]);
        count++;
    }
    while(at<length && args[at]==' ') at++;
    if(count!=4 || at<length || z[0]>15 || z[2]>31 || z[3]!=50 ||
       !equaln(v[3],"SHA256:",7)) {
        q9_putln(2,"Usage: q9ssh connect IPv4 port user SHA256:fingerprint");
        return Q9_ERR_PARAM;
    }
    char host[16],user[32],pin[56];uint32_t address;unsigned port;
    memcpy(host,v[0],z[0]);host[z[0]]=0;
    memcpy(user,v[2],z[2]);user[z[2]]=0;
    memcpy(pin,v[3],z[3]);pin[z[3]]=0;
    if(ipv4(host,z[0],&address) || number(v[1],z[1],&port)) {
        q9_putln(2,"SSH client requires a valid IPv4 address and port");
        return Q9_ERR_PARAM;
    }
    byte probe[16];
    if(q9_seed(probe,sizeof probe)) {
        q9_putln(2,"SSH client requires an entropy device");
        return Q9_ERR_NOTRDY;
    }
    memset(probe,0,sizeof probe);
    fd=q9_socket(Q9_SOCK_STREAM);
    if(fd<0) return -fd;
    int rc=-Q9_ERR_NOTRDY;
    for(unsigned i=0;i<750;i++) {
        rc=q9_connect(fd,address,(uint16_t)port);
        if(rc!=-Q9_ERR_EAGAIN) break;
        q9_sleep(2);
    }
    if(rc) { q9_close(fd);q9_putln(2,"SSH TCP connection failed");return -rc; }
    if(wolfSSH_Init()) { q9_close(fd);return Q9_ERR_NOTRDY; }
    WOLFSSH_CTX *ctx=wolfSSH_CTX_new(WOLFSSH_ENDPOINT_CLIENT,NULL);
    if(!ctx) { q9_close(fd);wolfSSH_Cleanup();return Q9_ERR_NOTRDY; }
    wolfSSH_SetIORecv(ctx,io_recv);wolfSSH_SetIOSend(ctx,io_send);
    wolfSSH_CTX_SetPublicKeyCheck(ctx,fingerprint);
    wolfSSH_SetUserAuth(ctx,user_auth);wolfSSH_SetUserAuthTypes(ctx,user_auth_types);
    WOLFSSH *ssh=wolfSSH_new(ctx);
    if(!ssh) rc=-1;
    else {
        wolfSSH_SetPublicKeyCheckCtx(ssh,pin);
        rc=wolfSSH_SetUsername(ssh,user);
        if(!rc) rc=wolfSSH_set_fd(ssh,(WS_SOCKET_T)fd);
        if(!rc) rc=wolfSSH_SetChannelType(ssh,WOLFSSH_SESSION_TERMINAL,NULL,0);
        if(!rc) {
            for(unsigned i=0;i<10000;i++) {
                rc=wolfSSH_connect(ssh);
                if(rc==WS_SUCCESS) break;
                int err=wolfSSH_get_error(ssh);
                if(err!=WS_WANT_READ && err!=WS_WANT_WRITE) break;
                q9_sleep(2);
            }
        }
        if(rc==WS_SUCCESS) rc=terminal(ssh);
        if(rc<0) {
            q9_puts(2,"SSH connect failed ");q9_putu32(2,(unsigned)-wolfSSH_get_error(ssh));q9_putln(2,"");
        }
        wolfSSH_free(ssh);
    }
    memset(password,0,sizeof password);memset(pin,0,sizeof pin);
    wolfSSH_CTX_free(ctx);wolfSSH_Cleanup();
    q9_shutdown(fd);q9_close(fd);
    return rc<0?Q9_ERR_NOTRDY:0;
}
