/* Local one-connection fixture. No command interpreter or file access
 * requested by the peer. All paths are fixed synthetic test fixtures. */
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "session.h"
#include <stdlib.h>
#include <unistd.h>

int q9_seed(unsigned char *p,unsigned n)
{
    arc4random_buf(p,n);
    return 0;
}
static int receive(WOLFSSH *ssh,void *p,word32 n,void *ctx)
{
    (void)ssh;(void)ctx;
    int rc=read(0,p,n>440?440:n);
    return rc>0?rc:WS_CBIO_ERR_CONN_CLOSE;
}
static int transmit(WOLFSSH *ssh,void *p,word32 n,void *ctx)
{
    (void)ssh;(void)ctx;
    return write(0,p,n>440?440:n);
}

static unsigned load(const char *name,byte *b)
{
    FILE *fp=fopen(name,"rb");
    assert(fp);
    unsigned n=fread(b,1,1024,fp);
    assert(n && n<1024 && !ferror(fp));
    fclose(fp);return n;
}
static int shell(WOLFSSH *ssh)
{
    byte b[8];
    if(wolfSSH_stream_read(ssh,b,sizeof b)!=5 || memcmp(b,"ping\n",5)) return -1;
    return wolfSSH_stream_send(ssh,(byte*)"pong\n",5)==5?0:-1;
}
static int commit(const char *name,const byte *b,unsigned n)
{
    if(strcmp(name,"netip") || n!=65539) return -1;
    for(unsigned i=0;i<n;i++) if(b[i]!=(byte)i) return -1;
    return 0;
}
int main(void)
{
    byte host[1024],pub[1024];
    static byte buf[65539];
    struct q9_ssh_identity id={host,pub,load("host.der",host),load("blob",pub)};
    struct q9_upload out={buf,sizeof buf,commit};
    assert(wolfSSH_Init()==0);
    WOLFSSH_CTX *ctx=q9_ssh_context(&id);
    assert(ctx);
    wolfSSH_SetIORecv(ctx,receive);
    wolfSSH_SetIOSend(ctx,transmit);
    WOLFSSH *ssh=wolfSSH_new(ctx);
    assert(ssh);
    int rc=q9_ssh_session(ssh,&id,shell,&out);
    if(!rc) wolfSSH_stream_exit(ssh,0);
    else fprintf(stderr,"session rejected (%d)\n",wolfSSH_get_error(ssh));
    wolfSSH_free(ssh);wolfSSH_CTX_free(ctx);wolfSSH_Cleanup();
    return rc!=0;
}
