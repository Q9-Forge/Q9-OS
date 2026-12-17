#include "client.h"
#include <string.h>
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
static void put_signed(int path,int value)
{
    if(value<0) {
        q9_puts(path,"-");
        value=-value;
    }
    q9_putu32(path,(unsigned)value);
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

#include "identity.h"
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
        int ready=q9_ready(0);
        /* Console drivers report an empty queue as zero or NOTRDY. */
        if(!ready || ready==-Q9_ERR_NOTRDY || ready==-Q9_ERR_EAGAIN) {
            if(q9_sleep(1)<0) { q9_setopt(0,(char *)&saved);return -1; }
            continue;
        }
        if(ready<0) { q9_setopt(0,(char *)&saved);return -1; }
        byte ch;
        int n=q9_readkey(0,&ch,1);
        if(n==-Q9_ERR_NOTRDY || n==-Q9_ERR_EAGAIN) continue;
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
    if(identity.size) {
        if(type!=WOLFSSH_USERAUTH_PUBLICKEY) return WOLFSSH_USERAUTH_FAILURE;
        WS_UserAuthData_PublicKey *pk=&data->sf.publicKey;
        pk->publicKeyType=algorithm;pk->publicKeyTypeSz=sizeof algorithm-1;
        pk->publicKey=identity.blob;pk->publicKeySz=sizeof identity.blob;
        pk->privateKey=identity.der;pk->privateKeySz=identity.size;
        return WOLFSSH_USERAUTH_SUCCESS;
    }
    if(type!=WOLFSSH_USERAUTH_PASSWORD || ask_password())
        return WOLFSSH_USERAUTH_FAILURE;
    data->sf.password.password=(byte *)password;
    data->sf.password.passwordSz=(word32)strlen(password);
    return WOLFSSH_USERAUTH_SUCCESS;
}
static int user_auth_types(WOLFSSH *ssh,void *ctx)
{
    (void)ssh;(void)ctx;
    return identity.size?WOLFSSH_USERAUTH_PUBLICKEY:WOLFSSH_USERAUTH_PASSWORD;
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
#include "../../../lib/terminal/vt.h"
static struct vt display;

static int console_write(void *ctx,const byte *data,unsigned len)
{
    (void)ctx;
    while(len) {
        int n=q9_write(1,data,len);
        if(n<=0 || (unsigned)n>len) return -1;
        data+=n;len-=n;
    }
    return 0;
}

static unsigned grid_size(void)
{
    uint32_t grid=0;
    if(q9_getstat(1,Q9A_SS_WSIZE,&grid) || !(grid&65535) || !(grid>>16))
        return (24U<<16)|80;
    return grid;
}

static int terminal(WOLFSSH *ssh,int window)
{
    struct q9a_scf_path_options saved,raw;
    if(q9_getopt(0,(char *)&saved)) return -1;
    raw=saved;
    raw.pd_echo=raw.pd_intr=raw.pd_quit=0;
    if(q9_setopt(0,(char *)&raw)) return -1;
    byte out[1024];
    struct vt *v=&display;
    unsigned grid=0,ticks=0,escape_idle=0;
    int rc=0;
    v->queued=0;
    if(!window) q9_putln(1,"SSH connected. Ctrl+] disconnects.");
    for(;;) {
        if(window && !(ticks++%12)) {
            unsigned size=grid_size();
            if(size!=grid) {
                if(!grid) vt_init(v,size&65535,size>>16);
                else vt_resize(v,size&65535,size>>16);
                int r=wolfSSH_ChangeTerminalSize(ssh,v->cols,v->rows,0,0);
                if(r!=WS_SUCCESS) {
                    int e=wolfSSH_get_error(ssh);
                    if(e!=WS_WANT_WRITE && e!=WS_WANT_READ) { rc=-1;break; }
                } else grid=size;
            }
        }
        int n=wolfSSH_stream_read(ssh,out,sizeof out);
        if(n>0) {
            if(window) vt_feed(v,out,n);
            else if(console_write(NULL,out,n)) { rc=-1;break; }
        } else {
            int err=wolfSSH_get_error(ssh);
            if(err==WS_EOF || err==WS_CHANNEL_CLOSED) break;
            if(err!=WS_WANT_READ && err!=WS_WANT_WRITE && err!=WS_CHAN_RXD &&
               err!=WS_REKEYING) { rc=-1;break; }
        }
        if(window && vt_flush(v,console_write,NULL)) { rc=-1;break; }
        if(v->queued<sizeof v->queue-40) {
            int ready=q9_ready(0);
            if(ready>0) {
                byte ch;
                int got=q9_readkey(0,&ch,1);
                if(got>0) {
                    if(ch==29) break;
                    if(window) vt_key(v,ch);
                    else v->queue[v->queued++]=ch;
                    escape_idle=0;
                } else if(got<0 && got!=-Q9_ERR_NOTRDY && got!=-Q9_ERR_EAGAIN) {
                    rc=-1;break;
                }
            } else if(ready<0 && ready!=-Q9_ERR_NOTRDY && ready!=-Q9_ERR_EAGAIN) {
                rc=-1;break;
            } else if(window && v->key_state && ++escape_idle>=3) vt_key_timeout(v);
        }
        if(v->queued) {
            int sent=wolfSSH_stream_send(ssh,v->queue,v->queued);
            if(sent>0 && (unsigned)sent<=v->queued) {
                v->queued-=sent;
                for(unsigned i=0;i<v->queued;i++) v->queue[i]=v->queue[i+sent];
            } else {
                int e=wolfSSH_get_error(ssh);
                if(e!=WS_WANT_WRITE && e!=WS_WANT_READ && e!=WS_CHAN_RXD &&
                   e!=WS_WINDOW_FULL && e!=WS_REKEYING) { rc=-1;break; }
            }
        }
        if(q9_sleep(1)<0) { rc=-1;break; }
    }
    if(window && vt_finish(v,console_write,NULL)) rc=-1;
    memset(v,0,sizeof *v);
    q9_setopt(0,(char *)&saved);
    q9_putln(1,"");
    memset(out,0,sizeof out);
    if(rc) q9_putln(2,"SSH terminal I/O failed");
    return rc;
}

#include "copy.h"
#include "hosts.h"
int q9_ssh_client(const char *args,unsigned length)
{
    int window=length>=3 && equaln(args,"-w ",3);
    if(window) { args+=3;length-=3; }
    int copying=length>=3 && equaln(args,"-c ",3);
    struct copy_paths paths={0};
    char config[160];
    const char *alias=args;
    unsigned alen=length;
    if(copying && parse_copy(args+3,length-3,&paths,&alias,&alen)) {
        q9_putln(2,"Usage: scp source host:destination or scp host:source destination");
        return Q9_ERR_PARAM;
    }
    unsigned first=0;
    while(first<length && args[first]!=' ') first++;
    if(copying || first==length) {
        if(lookup_host(alias,alen,config,&length)) {
            q9_putln(2,"Check host alias in /dd/SYS/sshconfig");return Q9_ERR_PARAM;
        }
        args=config;
    }
    int keyed=args==config && length>4 && equaln(args+length-4," key",4);
    if(keyed) length-=4;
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
        q9_putln(2,"Usage: q9ssh connect [-w] IPv4 port user SHA256:fingerprint");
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
    /* Keep the offer to algorithms we build and that the stock macOS SSH
     * server supports. The library's broad defaults include optional KEX
     * algorithms that are not part of this small embedded crypto build. */
    int algo_rc=wolfSSH_CTX_SetAlgoListKex(ctx,"ecdh-sha2-nistp256");
    if(!algo_rc) algo_rc=wolfSSH_CTX_SetAlgoListKey(ctx,"ecdsa-sha2-nistp256");
    if(!algo_rc) algo_rc=wolfSSH_CTX_SetAlgoListCipher(ctx,"aes128-gcm@openssh.com");
    if(algo_rc) {
        q9_puts(2,"SSH algorithm setup failed ");q9_putu32(2,(unsigned)-algo_rc);q9_putln(2,"");
        wolfSSH_CTX_free(ctx);q9_close(fd);wolfSSH_Cleanup();return Q9_ERR_NOTRDY;
    }
    wolfSSH_SetIORecv(ctx,io_recv);wolfSSH_SetIOSend(ctx,io_send);
    wolfSSH_CTX_SetPublicKeyCheck(ctx,fingerprint);
    wolfSSH_SetUserAuth(ctx,user_auth);wolfSSH_SetUserAuthTypes(ctx,user_auth_types);
    WOLFSSH *ssh=wolfSSH_new(ctx);
    if(!ssh) rc=-1;
    else {
        wolfSSH_SetPublicKeyCheckCtx(ssh,pin);
        rc=keyed?load_identity():0;
        if(rc) q9_putln(2,"Cannot load SSH client identity");
        if(!rc) rc=wolfSSH_SetUsername(ssh,user);
        if(!rc) rc=wolfSSH_set_fd(ssh,(WS_SOCKET_T)fd);
        if(!rc) rc=copying?wolfSSH_SetChannelType(ssh,WOLFSSH_SESSION_SUBSYSTEM,(byte *)"sftp",4):
                            wolfSSH_SetChannelType(ssh,WOLFSSH_SESSION_TERMINAL,NULL,0);
        if(!rc) {
            for(unsigned i=0;i<10000;i++) {
                rc=wolfSSH_connect(ssh);
                if(rc==WS_SUCCESS) break;
                int err=wolfSSH_get_error(ssh);
                if(err!=WS_WANT_READ && err!=WS_WANT_WRITE) break;
                q9_sleep(2);
            }
        }
        clear_identity();
        memset(password,0,sizeof password);
        if(rc==WS_SUCCESS) rc=copying?copy_file(ssh,&paths):terminal(ssh,window);
        else if(rc<0) {
            q9_puts(2,"SSH connect failed rc ");put_signed(2,rc);
            q9_puts(2," wolf ");put_signed(2,wolfSSH_get_error(ssh));q9_putln(2,"");
        }
        wolfSSH_free(ssh);
    }
    memset(password,0,sizeof password);memset(pin,0,sizeof pin);
    wolfSSH_CTX_free(ctx);wolfSSH_Cleanup();
    q9_shutdown(fd);q9_close(fd);
    return rc<0?Q9_ERR_NOTRDY:0;
}
