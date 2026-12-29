/* Local one-connection fixture. No command interpreter or file access
 * requested by the peer. All paths are fixed synthetic test fixtures. */
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "session.h"
#include "authorized.h"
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
static int shell(WOLFSSH *ssh,const char *name,const char *args)
{
    if(name) {
        if(strcmp(name,"sample") || strcmp(args,"-x foo")) return -1;
        return wolfSSH_stream_send(ssh,(byte*)"ok",2)==2?37:-1;
    }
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
static FILE *fp;
static int info(const char *path,unsigned *n)
{
    if(strcmp(path,"/dd/scripts/test.bin")) return -1;
    FILE *in=fopen("result","rb");
    if(!in) return -1;
    fseek(in,0,SEEK_END);*n=ftell(in);
    return fclose(in);
}
static int begin(const char *path,int writing,unsigned *n,const char *hashes)
{
    if(hashes) return -1;
    if(strcmp(path,"/dd/scripts/test.bin")) return -1;
    if(writing?!info(path,n):info(path,n)) return -1;
    fp=fopen(writing?"stage":"result",writing?"wb":"rb");
    return !fp;
}
static int fetch(unsigned off,byte *p,unsigned n)
{
    return fseek(fp,off,SEEK_SET) || fread(p,1,n,fp)!=n;
}
static int store(const byte *p,unsigned n) { return fwrite(p,1,n,fp)!=n; }
static int finish(int publish)
{
    if(fclose(fp)) return -1;
    if(publish) return rename("stage","result");
    remove("stage");return 0;
}
static const struct q9_files files={info,begin,fetch,store,finish};
int main(void)
{
    byte host[1024],pub[1024],keys[Q9_SSH_KEYS_LIST];
    static byte buf[65539];
    /* A "keys" file in authorized_keys form takes precedence over the single "blob". */
    int size;
    FILE *text=fopen("keys","rb");
    if(text) {
        static char lines[Q9_SSH_KEYS_TEXT];
        unsigned n=fread(lines,1,sizeof lines,text);
        fclose(text);
        size=q9_ssh_keys_parse(lines,n,keys,sizeof keys);
    } else size=q9_ssh_key_add(keys,0,sizeof keys,pub,load("blob",pub));
    if(size<=0) { fprintf(stderr,"keys rejected\n");return 2; }
    struct q9_ssh_identity id={host,keys,load("host.der",host),(unsigned)size};
    struct q9_upload out={buf,sizeof buf,&files,commit};
    assert(wolfSSH_Init()==0);
    WOLFSSH_CTX *ctx=q9_ssh_context(&id);
    assert(ctx);
    wolfSSH_SetIORecv(ctx,receive);
    wolfSSH_SetIOSend(ctx,transmit);
    WOLFSSH *ssh=wolfSSH_new(ctx);
    assert(ssh);
    int rc=q9_ssh_session(ssh,&id,shell,&out);
    if(rc>=0) wolfSSH_stream_exit(ssh,rc);
    else fprintf(stderr,"session rejected (%d)\n",wolfSSH_get_error(ssh));
    wolfSSH_free(ssh);wolfSSH_CTX_free(ctx);wolfSSH_Cleanup();
    return rc<0;
}
