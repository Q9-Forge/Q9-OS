#include <string.h>
#include "session.h"
#include "authorized.h"

/* Only an exact match with one of the authorized SSH public-key blobs is
 * eligible. wolfSSH verifies the signature before it grants the session. */
static int authenticate(byte type,WS_UserAuthData *d,void *arg)
{
    const struct q9_ssh_identity *id=arg;
    if(type!=WOLFSSH_USERAUTH_PUBLICKEY || !id || !d || d->usernameSz!=2 ||
       memcmp(d->username,"q9",2)) return WOLFSSH_USERAUTH_FAILURE;
    const unsigned char *blob;
    unsigned n,offset=0;
    while(q9_ssh_key_next(id->authorized_keys,id->authorized_size,&offset,&blob,&n))
        if(d->sf.publicKey.publicKeySz==n && !memcmp(d->sf.publicKey.publicKey,blob,n))
            return WOLFSSH_USERAUTH_SUCCESS;
    return WOLFSSH_USERAUTH_FAILURE;
}
static int methods(WOLFSSH *ssh,void *ctx)
{
    (void)ssh;(void)ctx;
    return WOLFSSH_USERAUTH_PUBLICKEY;
}
WOLFSSH_CTX *q9_ssh_context(const struct q9_ssh_identity *id)
{
    if(!id || !id->host_der || !id->host_size || !id->authorized_keys ||
       !id->authorized_size) return NULL;
    WOLFSSH_CTX *ctx=wolfSSH_CTX_new(WOLFSSH_ENDPOINT_SERVER,NULL);
    if(!ctx) return NULL;
    wolfSSH_SetUserAuth(ctx,authenticate);
    wolfSSH_SetUserAuthTypes(ctx,methods);
    if(wolfSSH_CTX_UsePrivateKey_buffer(ctx,id->host_der,id->host_size,WOLFSSH_FORMAT_ASN1)) {
        wolfSSH_CTX_free(ctx);return NULL;
    }
    return ctx;
}
static int transfer(WOLFSSH *ssh,byte *p,unsigned n,int send)
{
    while(n) {
        int r=send?wolfSSH_stream_send(ssh,p,n):wolfSSH_stream_read(ssh,p,n);
        if(r<=0 || (unsigned)r>n) return -1;
        p+=r;n-=r;
    }
    return 0;
}
#include "wire.h"
static int reply(WOLFSSH *ssh,unsigned kind,unsigned id,unsigned value)
{
    byte p[21]={0};
    unsigned len=kind==2?5:kind==102?10:17;
    put(p,len);p[4]=kind;put(p+5,id);put(p+9,value);
    if(kind==102) p[13]='Q';
    return transfer(ssh,p,len+4,1);
}
/* A bare name always goes through the module installer. A normal file
 * needs an explicit, unambiguous path under a public data directory. */
int q9_path_type(const char *s,unsigned len)
{
    if(!len || len>=128) return -1;
    unsigned start=0;
    if(len>4 && !memcmp(s,"/dd/",4)) {
        start=4;
        while(start<len && s[start]!='/') start++;
        unsigned n=start-4;
        if(start==len || !((n==7 && !memcmp(s+4,"scripts",7)) ||
           (n==5 && (!memcmp(s+4,"games",5) || !memcmp(s+4,"files",5))) ||
           (n==4 && !memcmp(s+4,"cmds",4)))) return -1;
        start++;
    }
    unsigned part=start;
    for(unsigned i=start;i<=len;i++) {
        char c=s[i];
        if(i==len || (start && c=='/')) {
            if(i==part || i-part>63 || s[part]=='.' || s[i-1]=='.') return -1;
            /* Keep temporary worker files out of the transfer namespace. */
            if(i-part==10) {
                static const char pattern[]="q9scp0.tmp";
                unsigned j=0;
                for(;j<7;j++) {
                    char ch=s[part+j];
                    if(ch>='A' && ch<='Z') ch+='a'-'A';
                    if(j==5?(ch<'0' || ch>'9'):ch!=pattern[j]) break;
                }
                if(j==7) return -1;
            }
            part=i+1;
        } else if(!(c>='a' && c<='z') && !(c>='0' && c<='9') &&
                  !(start && ((c>='A' && c<='Z') || c=='_' || c=='-' || c=='.')))
            return -1;
    }
    return start!=0;
}
static int attrs(WOLFSSH *ssh,unsigned id,unsigned size)
{
    byte p[25]={0};
    put(p,21);p[4]=105;put(p+5,id);put(p+9,5);
    put(p+17,size);put(p+21,0100644);
    return transfer(ssh,p,sizeof p,1);
}
static int handle(WOLFSSH *ssh,byte *h,unsigned n)
{
    return transfer(ssh,h,n,0) || get(h)!=1 || h[4]!='Q';
}
/* One file per subsystem. Only CLOSE can publish a completed upload. */
static int requests(WOLFSSH *ssh,struct q9_upload *out,int *active)
{
    byte h[32];
    char name[264];
    unsigned used=0;
    int opened=0,reading=0;
    const struct q9_files *files=out->files;
    if(transfer(ssh,h,9,0) || get(h)!=5 || h[4]!=1 || get(h+5)<3 ||
       reply(ssh,2,3,0)) return -1;
    for(;;) {
        if(transfer(ssh,h,9,0)) return -1;
        unsigned size=get(h),kind=h[4],id=get(h+5);
        if(size<5 || size>262144) return -1;
        unsigned n=size-5;
        if(kind==6 && opened && !reading) {
            if(n<=17 || handle(ssh,h,17) || get(h+5) || get(h+9)!=used ||
               get(h+13)!=n-17 || n-17>~0U-used) return -1;
            unsigned len=n-17;
            if(*active) {
                if(len>out->capacity || transfer(ssh,out->bytes,len,0) ||
                   files->write(out->bytes,len)) return -1;
            } else if(len>out->capacity-used || transfer(ssh,out->bytes+used,len,0)) return -1;
            used+=len;
            if(reply(ssh,101,id,0)) return -1;
        } else if(kind==5 && reading) {
            if(n!=17 || handle(ssh,h,17) || get(h+5) || !get(h+13)) return -1;
            unsigned pos=get(h+9),len=get(h+13);
            if(pos>=used) {
                if(reply(ssh,101,id,1)) return -1;
                continue;
            }
            if(len>used-pos) len=used-pos;
            if(len>32768) len=32768;
            if(len>out->capacity || files->read(pos,out->bytes,len)) return -1;
            put(h,9+len);h[4]=103;put(h+5,id);put(h+9,len);
            if(transfer(ssh,h,13,1) || transfer(ssh,out->bytes,len,1)) return -1;
        } else if(kind==8 && opened) {
            if(n!=5 || handle(ssh,h,5) || attrs(ssh,id,used)) return -1;
        } else if(kind==10 && opened && !reading) {
            if((n!=13 && n!=17) || handle(ssh,h,n) ||
               (n==13?get(h+5)!=4:(get(h+5)!=1 || get(h+9) || get(h+13)!=used)) ||
               reply(ssh,101,id,0)) return -1;
        } else if(kind==4 && opened) {
            if(n!=5 || handle(ssh,h,5)) return -1;
            int failed=*active?files->finish(!reading):(!used || out->commit(name,out->bytes,used));
            *active=0;
            if(reply(ssh,101,id,failed?4:0)) return -1;
            return failed?-1:0;
        } else if(!opened && (kind==3 || kind==17 || kind==7)) {
            if(n<5 || transfer(ssh,h,4,0)) return -1;
            unsigned len=get(h);
            if(!len || len>=sizeof name || len>n-4 || transfer(ssh,(byte*)name,len,0)) return -1;
            name[len]=0;
            /* Explicit sync carries the previous and desired SHA-256.
             * Ordinary scp OPEN stays create-only. */
            const char *hashes=NULL,*path=name;
            if(len>134 && !memcmp(name,"/sync/",6)) {
                hashes=name+6;
                path=hashes+128;
                for(unsigned i=0;i<128;i++) {
                    char c=hashes[i];
                    if(!(c>='0' && c<='9') && !(c>='a' && c<='f') &&
                       !(i<64 && c=='-')) return -1;
                }
            }
            int file=q9_path_type(path,len-(path-name));
            if(hashes && file!=1) return -1;
            if(file<0 || (file && !files)) return -1;
            n-=4+len;
            if(kind!=3) {
                unsigned bytes=0;
                if(n) return -1;
                if(file && !files->stat(path,&bytes)) {
                    if(attrs(ssh,id,bytes)) return -1;
                } else if(reply(ssh,101,id,2)) return -1;
            } else {
                if(n<8 || n>sizeof h || transfer(ssh,h,n,0) ||
                   !((n==8 && get(h+4)==0) || (n==12 && get(h+4)==4))) return -1;
                unsigned flags=get(h);
                reading=flags==1;
                /* Q9 scp requests WRITE | CREAT | EXCL. Only ordinary new
                 * files can honor EXCL. Module and sync installs may replace. */
                int exclusive=flags==0x2a && file && !hashes;
                if(reading?!file:(flags!=26 && flags!=10 && !exclusive)) return -1;
                if(file) {
                    if((reading && hashes) || files->open(path,!reading,&used,hashes)) {
                        reply(ssh,101,id,4);return -1;
                    }
                    *active=1;
                }
                opened=1;
                if(reply(ssh,102,id,1)) return -1;
            }
        } else return -1;
    }
}
static int upload(WOLFSSH *ssh,struct q9_upload *out)
{
    if(!out || !out->bytes || !out->commit) return -1;
    int active=0;
    int rc=requests(ssh,out,&active);
    if(active) out->files->finish(0);
    return rc;
}
int q9_ssh_session(WOLFSSH *ssh,const struct q9_ssh_identity *id,
                   int (*shell)(WOLFSSH *,const char *,const char *),struct q9_upload *out)
{
    wolfSSH_SetUserAuthCtx(ssh,(void *)id);
    if(wolfSSH_accept(ssh)!=WS_SUCCESS) return -1;
    switch(wolfSSH_GetSessionType(ssh)) {
    case WOLFSSH_SESSION_SHELL:
    case WOLFSSH_SESSION_TERMINAL:
        return shell?shell(ssh,NULL,NULL):-1;
    case WOLFSSH_SESSION_EXEC: {
        /* One program and a Q9 parameter string. Never feed this to a shell. */
        char line[512];
        unsigned n=wolfSSH_GetSessionCommandSz(ssh),split=n;
        const char *command=wolfSSH_GetSessionCommand(ssh);
        if(!shell || !command || !n || n>=sizeof line) return -1;
        for(unsigned i=0;i<n;i++) {
            char c=line[i]=command[i];
            if(c==' ' && split==n) split=i;
            if(c<32 || c>126 || c=='|' || c=='<' || c=='>' || c=='&' || c==';') return -1;
            if(i<split && !(c>='a' && c<='z') && !(c>='A' && c<='Z') &&
               !(c>='0' && c<='9') && c!='_' && c!='-') return -1;
        }
        if(!split || split>63) return -1;
        line[split]=line[n]=0;
        while(split<n && (!line[split] || line[split]==' ')) split++;
        return shell(ssh,line,line+split);
    }
    case WOLFSSH_SESSION_SUBSYSTEM:
        if(wolfSSH_GetSessionCommandSz(ssh)==4 &&
           !memcmp(wolfSSH_GetSessionCommand(ssh),"sftp",4)) return upload(ssh,out);
        break;
    default: break;
    }
    return -1;
}
