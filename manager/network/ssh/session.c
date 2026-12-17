#include <string.h>
#include "session.h"

/* Only an exact SSH public-key blob match is eligible. wolfSSH verifies
 * the signature before it grants the session. */
static int authenticate(byte type,WS_UserAuthData *d,void *arg)
{
    const struct q9_ssh_identity *id=arg;
    if(type==WOLFSSH_USERAUTH_PUBLICKEY && id && d && d->usernameSz==2 &&
       !memcmp(d->username,"q9",2) && d->sf.publicKey.publicKeySz==id->authorized_size &&
       !memcmp(d->sf.publicKey.publicKey,id->authorized_blob,id->authorized_size))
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
    if(!id || !id->host_der || !id->host_size || !id->authorized_blob ||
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
static unsigned get(const byte *p)
{
    return (unsigned)p[0]<<24 | (unsigned)p[1]<<16 | (unsigned)p[2]<<8 | p[3];
}
static void put(byte *p,unsigned v)
{
    p[0]=v>>24;p[1]=v>>16;p[2]=v>>8;p[3]=v;
}
static int reply(WOLFSSH *ssh,unsigned kind,unsigned id,unsigned value)
{
    byte p[21]={0};
    unsigned len=kind==2?5:kind==102?10:17;
    put(p,len);p[4]=kind;put(p+5,id);put(p+9,value);
    if(kind==102) p[13]='Q';
    return transfer(ssh,p,len+4,1);
}
/* SFTP v3 subset for OpenSSH scp uploads. One flat, write-only staging
 * namespace. No directory traversal, downloads, exec or host filesystem. */
static int upload(WOLFSSH *ssh,struct q9_upload *out)
{
    byte h[32];
    char name[32];
    unsigned used=0;
    int opened=0;
    if(!out || !out->bytes || !out->commit || transfer(ssh,h,9,0) ||
       get(h)!=5 || h[4]!=1 || get(h+5)<3 || reply(ssh,2,3,0)) return -1;
    for(;;) {
        if(transfer(ssh,h,9,0)) return -1;
        unsigned size=get(h),kind=h[4],id=get(h+5);
        if(size<5 || size>262144) return -1;
        unsigned n=size-5;
        if(kind==6 && opened) {
            if(n<=17 || transfer(ssh,h,17,0) || get(h)!=1 || h[4]!='Q' ||
               get(h+5) || get(h+9)!=used || get(h+13)!=n-17 ||
               n-17>out->capacity-used || transfer(ssh,out->bytes+used,n-17,0)) return -1;
            used+=n-17;
            if(reply(ssh,101,id,0)) return -1;
        } else if(kind==10 && opened) {
            /* scp sends the final size or mode after WRITE. Install permissions
             * are always determined by the receiving filesystem. */
            if((n!=13 && n!=17) || transfer(ssh,h,n,0) || get(h)!=1 || h[4]!='Q' ||
               (n==13?get(h+5)!=4:(get(h+5)!=1 || get(h+9) || get(h+13)!=used)) || reply(ssh,101,id,0)) return -1;
        } else if(kind==4 && opened) {
            if(n!=5 || transfer(ssh,h,n,0) || get(h)!=1 || h[4]!='Q') return -1;
            int failed=!used || out->commit(name,out->bytes,used);
            if(reply(ssh,101,id,failed?4:0)) return -1;
            return failed?-1:0;
        } else if(!opened && (kind==3 || kind==17 || kind==7)) {
            if(n<5 || transfer(ssh,h,4,0)) return -1;
            unsigned len=get(h);
            if(!len || len>=sizeof name || len>n-4 || transfer(ssh,(byte*)name,len,0)) return -1;
            name[len]=0;
            for(unsigned i=0;i<len;i++)
                if(!(name[i]>='a' && name[i]<='z') && !(name[i]>='0' && name[i]<='9'))
                    return -1;
            n-=4+len;
            if(kind!=3) {
                if(n || reply(ssh,101,id,2)) return -1;
            } else {
                if(n<8 || n>sizeof h || transfer(ssh,h,n,0) || (get(h)!=26 && get(h)!=10) ||
                   !((n==8 && get(h+4)==0) || (n==12 && get(h+4)==4))) return -1;
                opened=1;
                if(reply(ssh,102,id,1)) return -1;
            }
        } else return -1;
    }
}
int q9_ssh_session(WOLFSSH *ssh,const struct q9_ssh_identity *id,
                   int (*shell)(WOLFSSH *),struct q9_upload *out)
{
    wolfSSH_SetUserAuthCtx(ssh,(void *)id);
    if(wolfSSH_accept(ssh)!=WS_SUCCESS) return -1;
    switch(wolfSSH_GetSessionType(ssh)) {
    case WOLFSSH_SESSION_SHELL:
    case WOLFSSH_SESSION_TERMINAL:
        return shell?shell(ssh):-1;
    case WOLFSSH_SESSION_SUBSYSTEM:
        if(wolfSSH_GetSessionCommandSz(ssh)==4 &&
           !memcmp(wolfSSH_GetSessionCommand(ssh),"sftp",4)) return upload(ssh,out);
        break;
    default: break;
    }
    return -1;
}
