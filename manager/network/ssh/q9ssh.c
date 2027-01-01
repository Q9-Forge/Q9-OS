/* One-shot or opt-in supervised SSH service. Each worker owns one PTY. */
#include "session.h"
#include "authorized.h"
#include "q9help.h"
#include "client.h"
#include <wolfssl/wolfcrypt/hash.h>
#include "q9socket.h"
#include "q9errno.h"
#include "q9pty.h"
#ifdef Q9_NATIVE_SSH
#include "abi.h"
#include "q9bluetooth.h"
extern int q9_is_system_user(void);
#endif
#include "../paramblock/net_install.h"
#include "../paramblock/startup_line.h"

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
static int load_host(byte *p,unsigned limit)
{
    int n=load(Q9_SSH_HOST_FILE,p,limit);
    return n?n:load(Q9_SSH_FORMER_HOST,p,limit);
}
/* Only a missing file counts as absent. Any other open error does not. */
static int absent(const char *name)
{
    int fd=q9_open(name,Q9_READ);
    if(fd>=0) { q9_close(fd);return 0; }
    return fd==-Q9_ERR_PNNF;
}
/* Authorized user keys: sshkeys (several, text) or the older single sshuser.bin.
 * An empty, oversized or unreadable sshkeys must not revive the older key. */
static int load_keys(byte *list,unsigned capacity)
{
    static char text[Q9_SSH_KEYS_TEXT];
    int n=load(Q9_SSH_KEYS_FILE,(byte *)text,sizeof text);
    if(n || !absent(Q9_SSH_KEYS_FILE)) {
        int used=n?q9_ssh_keys_parse(text,(unsigned)n,list,capacity):0;
        memset(text,0,sizeof text);
        if(used<=0) q9_putln(2,"SSH: " Q9_SSH_KEYS_FILE " rejected");
        return used>0?used:0;
    }
    byte blob[Q9_SSH_KEY_MAX];
    n=load(Q9_SSH_USER_FILE,blob,sizeof blob);
    int used=n?q9_ssh_key_add(list,0,capacity,blob,(unsigned)n):0;
    return used>0?used:0;
}
static int commit(const char *name,const byte *data,unsigned n)
{
    for(unsigned i=0;i<COUNT(targets);i++) {
        const struct destination *d=&targets[i];
        unsigned len=q9_strlen(name);
        if(len==q9_strlen(d->leaf) && equal(name,d->leaf,len)) {
            /* A network module may be supplied by q9boot with no SD copy.
             * Permit a validated /dd/MODULES override to be created once. */
            int create=q9_streq(name,"sntp") ||
                       (q9_streq(d->dir,"/dd/MODULES") && d->type);
            return install_target(d,data,n,create);
        }
    }
    return -1;
}
/* Hash files in bounded chunks. Only the fixed installer list and the
 * ordinary copy namespace are eligible for inventory requests. */
static void format_digest(const byte hash[32],char hex[65])
{
    for(unsigned i=0;i<64;i++)
        hex[i]="0123456789abcdef"[(hash[i/2]>>(i%2?0:4))&15];
    hex[64]=0;
}
static int digest(const char *path,char hex[65])
{
    int fd=q9_open(path,Q9_READ);
    if(fd<0) return -fd;
    unsigned left=0;
    byte hash[32];
    wc_Sha256 sha;
    int rc=wc_InitSha256(&sha);
    if(!rc) {
        rc=q9_getstat(fd,Q9A_SS_SIZE,&left);
        while(!rc && left) {
            unsigned n=left>4096?4096:left;
            rc=q9_read(fd,verify_buffer,n)!=(int)n || wc_Sha256Update(&sha,verify_buffer,n);
            left-=n;
        }
        if(!rc) rc=wc_Sha256Final(&sha,hash);
        wc_Sha256Free(&sha);
    }
    if(q9_close(fd) || rc) return Q9_ERR_NOTRDY;
    format_digest(hash,hex);
    return 0;
}
static int inventory(WOLFSSH *ssh,const char *path)
{
    char line[67];
    const char *module=NULL;
    unsigned type=0;
    int kind=q9_path_type(path,q9_strlen(path));
    if(kind<0) return Q9_ERR_PARAM;
    if(!kind) {
        const struct destination *d=NULL;
        for(unsigned i=0;i<COUNT(targets);i++)
            if(q9_streq(path,targets[i].leaf)) d=&targets[i];
        if(!d) return Q9_ERR_PARAM;
        path=d->path;module=d->leaf;type=d->type;
    } else if(!memcmp(path,"/dd/cmds/",9)) {
        module=path+9;type=0x101;
    }
    int rc=digest(path,line);
    if(rc && rc!=Q9_ERR_PNNF) return rc;
    if(rc) memset(line,'-',64);
    line[64]=' ';
    line[65]='-';
    if(module && !type) line[65]='B';
    if(type) {
        const void *head=NULL;
        int err=q9_link(module,type,&head);
        if(!err) {
            /* A previous install may still be waiting for a reboot. Compare
             * the linked module image, never the process's private data. */
            unsigned n=q9a_read32((const byte*)head+4);
            byte hash[32];
            char live[65];
            int failed=n<Q9A_MODULE_HEADER || n>Q9_BOOT_LIMIT || wc_Sha256Hash(head,n,hash);
            if(q9_unlink(head) || failed) return Q9_ERR_NOTRDY;
            format_digest(hash,live);
            line[65]=equal(live,line,64)?'L':'S';
        } else if(err!=-Q9_ERR_MNF) return -err;
    }
    line[66]='\n';
    return wolfSSH_stream_send(ssh,(byte*)line,sizeof line)==sizeof line?0:-1;
}
/* Each worker handles one session. Stage beside the destination so
 * FATFM can publish with a single non-replacing directory rename. */
static struct {
    int fd,writing,replace;
    const char *hashes,*path;
    char parent[128],stage[144],leaf[64];
    unsigned offset;
} file;
static int file_stat(const char *path,unsigned *size)
{
    int fd=q9_open(path,Q9_READ);
    if(fd<0) return -1;
    int rc=q9_getstat(fd,Q9A_SS_SIZE,size);
    return q9_close(fd) || rc;
}
static int file_open(const char *path,int writing,unsigned *size,const char *hashes)
{
    file.path=path;file.hashes=hashes;
    file.replace=hashes && hashes[0]!='-';
    file.writing=writing;
    file.offset=*size=0;
    if(!writing) {
        file.fd=q9_open(path,Q9_READ);
        if(file.fd<0) return -1;
        if(!q9_getstat(file.fd,Q9A_SS_SIZE,size)) return 0;
        q9_close(file.fd);
        return -1;
    }
    int fd=q9_open(path,Q9_READ);
    if(fd>=0) {
        if(q9_close(fd) || !file.replace) return -1;
    } else if(fd!=-Q9_ERR_PNNF || file.replace) return -1;
    unsigned len=q9_strlen(path),off=len;
    while(off && path[off-1]!='/') off--;
    if(!off || len-off>=sizeof file.leaf) return -1;
    memcpy(file.parent,path,off-1);file.parent[off-1]=0;
    memcpy(file.leaf,path+off,len-off+1);
    if(!memcmp(path,"/dd/cmds/",9)) {
        if(off!=9) return -1;
        for(unsigned i=0;i<COUNT(targets);i++)
            if(q9_strieq(file.leaf,targets[i].leaf) ||
               q9_strieq(path,targets[i].backup) || q9_strieq(path,targets[i].stage)) return -1;
    }
    memcpy(file.stage,path,off);
    memcpy(file.stage+off,"q9scp0.tmp",11);
    file.stage[off+5]='0'+unit;
    file.fd=q9_create(file.stage,Q9_WRITE|Q9A_MODE_EXCL,Q9A_PERM_DEFAULT);
    return file.fd<0;
}
static int file_read(unsigned offset,byte *data,unsigned n)
{
    if(offset!=file.offset && q9_seek(file.fd,offset)) return -1;
    while(n) {
        unsigned chunk=n>4096?4096:n;
        if(q9_read(file.fd,data,chunk)!=(int)chunk) return -1;
        data+=chunk;offset+=chunk;n-=chunk;
    }
    file.offset=offset;
    return 0;
}
static int file_write(const byte *data,unsigned n)
{
    while(n) {
        unsigned chunk=n>4096?4096:n;
        if(q9_write(file.fd,data,chunk)!=(int)chunk) return -1;
        data+=chunk;file.offset+=chunk;n-=chunk;
    }
    return 0;
}
static int publish_copy(int dir)
{
    const char *stage=file.stage+q9_strlen(file.parent)+1;
    if(!file.replace) return move(dir,stage,file.leaf);
    /* FATFM refuses an existing backup. Never delete a recovery file
     * left by a failed or interrupted transaction. */
    char backup[144],hex[65];
    unsigned n=q9_strlen(file.stage);
    memcpy(backup,file.stage,n-3);
    memcpy(backup+n-3,"bak",4);
    const char *old=backup+q9_strlen(file.parent)+1;
    if(digest(file.path,hex) || !equal(hex,file.hashes,64) ||
       move(dir,file.leaf,old)) return -1;
    if(move(dir,stage,file.leaf)) {
        move(dir,old,file.leaf);
        return -1;
    }
    return remove_file(backup);
}
static int file_finish(int publish)
{
    int rc=q9_close(file.fd);
    if(!file.writing) return rc;
    unsigned size;
    if(!rc && publish && !file_stat(file.stage,&size) && size==file.offset) {
        char hex[65];
        if(file.hashes && (digest(file.stage,hex) || !equal(hex,file.hashes+64,64))) goto discard;
        if(q9_streq(file.parent,"/dd/cmds") &&
           (!size || size>sizeof verify_buffer || read_installed(file.stage)!=(int)size ||
            q9_boot_module(verify_buffer,size,Q9A_MODULE_SYNC)!=size ||
            !named(verify_buffer,size,file.leaf,0x101))) goto discard;
        int dir=q9_open(file.parent,Q9_READ|Q9_DIR);
        if(dir>=0) {
            rc=publish_copy(dir);
            int closed=q9_close(dir);
            if(!rc) return closed;
        }
    }
discard:
    remove_file(file.stage);
    return -1;
}
static const struct q9_files files={file_stat,file_open,file_read,file_write,file_finish};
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
#ifdef Q9_NATIVE_SSH
static int bluetooth_message(WOLFSSH *ssh, const char *message)
{
    byte buffer[16];
    unsigned size = q9_strlen(message);
    if (size > sizeof(buffer)) return Q9_ERR_PARAM;
    memcpy(buffer, message, size);
    return wolfSSH_stream_send(ssh, buffer, size) == (int)size ? 0 : Q9_ERR_NOTRDY;
}

/* An authenticated exec channel carries the binary key directly to IOMan.
 * No shell arguments, terminal echo, or transfer files carry key material. */
static int bluetooth_unlock(WOLFSSH *ssh, const char *args)
{
    if (!q9_is_system_user()) return Q9_ERR_PERMIT;
    int deliver = q9_streq(args, "deliver");
    if (!deliver && !q9_streq(args, "status")) return Q9_ERR_PARAM;
    int path = q9_open(Q9_BT_DEVICE, Q9_READ);
    if (path < 0) return -path;
    uint8_t state;
    int count = q9_read(path, &state, sizeof(state));
    int close_status = q9_close(path);
    if (count != sizeof(state) || close_status < 0) return Q9_ERR_NOTRDY;
    if (state == Q9_BT_VAULT_QUEUED) return bluetooth_message(ssh, "Q9BT1 queued\n");
    if (state == Q9_BT_VAULT_LOADED) return bluetooth_message(ssh, "Q9BT1 loaded\n");
    if (state != Q9_BT_VAULT_WAITING) return Q9_ERR_BMID;
    if (!deliver) return bluetooth_message(ssh, "Q9BT1 waiting\n");
    path = q9_open(Q9_BT_DEVICE, Q9_WRITE);
    if (path < 0) return -path;
    if (bluetooth_message(ssh, "Q9BT1 send\n")) {
        q9_close(path);
        return Q9_ERR_NOTRDY;
    }
    uint8_t key[Q9_BT_VAULT_KEY_SIZE];
    unsigned used = 0;
    for (unsigned tries = 0; tries < 250 && used < sizeof(key); ++tries) {
        int size = wolfSSH_stream_read(ssh, key + used, sizeof(key) - used);
        if (size > 0 && (unsigned)size <= sizeof(key) - used) used += (unsigned)size;
        else if (wolfSSH_get_error(ssh) == WS_WANT_READ) q9_sleep(1);
        else break;
    }
    int written = used == sizeof(key) ? q9_write(path, key, sizeof(key)) : -Q9_ERR_PARAM;
    volatile uint8_t *wipe = key;
    for (unsigned i = 0; i < sizeof(key); ++i) wipe[i] = 0;
    close_status = q9_close(path);
    if (written < 0) return -written;
    if (written != sizeof(key) || close_status < 0) return Q9_ERR_NOTRDY;
    return bluetooth_message(ssh, "Q9BT1 queued\n");
}
#endif

enum { SHELL_WAITS=45000,SHELL_POLL=2,SHELL_SPAN=1024 }; /* 15 minutes at 100 ticks */
/* The client is slow, or keys are being exchanged. Neither ends a session. */
static int transient(WOLFSSH *ssh,int error)
{
    if(error==WS_FATAL_ERROR || error==WS_ERROR) error=wolfSSH_get_error(ssh);
    return error==WS_WANT_READ || error==WS_WANT_WRITE || error==WS_CHAN_RXD ||
           error==WS_WINDOW_FULL || error==WS_REKEYING;
}
/* Take one packet, if there is one. Window credit and new keys arrive here.
 * Input data stays queued. A client without input sends its EOF at once. */
static int progress(WOLFSSH *ssh)
{
    int r=wolfSSH_worker(ssh,NULL);
    return r==WS_SUCCESS || r==WS_EOF || transient(ssh,r)?0:-1;
}
/* A slow client closes the channel only after it has written everything.
 * Disconnecting earlier would discard what it still holds. */
static void settle(WOLFSSH *ssh)
{
    interactive=1;
    for(unsigned idle=0;idle<SHELL_WAITS && !progress(ssh);idle++) q9_sleep(SHELL_POLL);
    interactive=0;
}
static int show(WOLFSSH *ssh,byte *p,unsigned n)
{
    for(unsigned idle=0;n && idle<SHELL_WAITS;idle++) {
        int r=wolfSSH_stream_send(ssh,p,n);
        if(r>0 && (unsigned)r<=n) { p+=r;n-=r;idle=0;continue; }
        if(!transient(ssh,r) || progress(ssh)) return -1;
        q9_sleep(SHELL_POLL);
    }
    return n?-1:0;
}
/* The program of an interactive session. With accounts a network terminal asks
 * for name and password like the console does. A password file that exists but
 * cannot be read also counts, so an error never opens a shell without login.
 * Remote commands and copies still need the key only, as a superuser. */
#ifdef Q9_NATIVE_SSH
#define Q9_SSH_ACCOUNTS "/dd/SYS/password"
static const char *session_program(void)
{
    return absent(Q9_SSH_ACCOUNTS)?"q9sh":"login";
}
#else
static const char *session_program(void) { return "q9sh"; }
#endif
static int shell(WOLFSSH *ssh,const char *name,const char *args)
{
#ifdef Q9_NATIVE_SSH
    if (name && q9_streq(name, "btunlock")) return bluetooth_unlock(ssh, args);
#endif
    if(name && q9_streq(name,"q9sum")) return inventory(ssh,args);
    int pid=0,master=name?q9_pty_program(unit,&pid,name,args):q9_pty_program(unit,&pid,session_program(),"");
    if(name && master<0) return -master;
    if(master<0) { q9_putln(2,"SSH PTY unavailable");return -1; }
    interactive=1;
    byte in[256];
    static byte out[SHELL_SPAN];
    int total=0,at=0,rc=-1;
    for(unsigned idle=0;idle<SHELL_WAITS;idle++) {
        if(!name && at==total) {
            int r=wolfSSH_stream_read(ssh,in,sizeof in);
            if(r>0) { total=r;at=0; }
            else {
                int error=wolfSSH_get_error(ssh);
                if(error==WS_REKEYING?progress(ssh):error!=WS_WANT_READ) break;
            }
        }
        if(at<total) {
            int r=q9_write(master,in+at,total-at);
            if(r>0) { at+=r;idle=0; }
            else if(r!=-Q9_ERR_EAGAIN) break;
        }
        int r=q9_read(master,out,sizeof out);
        if(r==-Q9_ERR_EOF) { rc=0;break; }
        if(r>0) {
            if(show(ssh,out,r)) break;
            idle=0;
            continue; /* a program may wait for the space */
        }
        if(r!=-Q9_ERR_EAGAIN) break;
        q9_sleep(SHELL_POLL);
    }
    interactive=0;
    q9_close(master);
    if(name && !rc) {
        uint32_t status=0;
        return q9_wait(&status)==pid?(int)(status&255):-1;
    }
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
    byte host[1024],probe[32];
    static byte keys[Q9_SSH_KEYS_LIST];
    if(q9_seed(probe,sizeof probe)) {
        q9_putln(2,"SSH requires an entropy device");return Q9_ERR_NOTRDY;
    }
    struct q9_ssh_identity id={host,keys,load_host(host,sizeof host),
        (unsigned)load_keys(keys,sizeof keys)};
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
    struct q9_upload up={received,sizeof received,&files,commit};
    int result=ssh?q9_ssh_session(ssh,&id,shell,&up):-1;
    if(result>=0) {
        if(!wolfSSH_stream_exit(ssh,result)) settle(ssh);
        rc=0;
    }
    if(resident && client_left) rc=0;
    if(rc && !resident) {
        q9_puts(2,"SSH session failed ");
        q9_putu32(2,ssh?-wolfSSH_get_error(ssh):0);
        q9_puts(2," IO ");q9_putu32(2,io_error);q9_putln(2,"");
    }
    if(ssh) wolfSSH_free(ssh);
    /* OpenSSH answers CHANNEL_CLOSE with final transport records. Allow
     * the client to finish first, keeping receive credit available while
     * its disconnect drains. Never wait indefinitely for a silent peer. */
    for(unsigned i=0;!rc && !client_left && i<24;i++) {
        int n=q9_read(socket_fd,io,sizeof io);
        if(n==-Q9_ERR_EAGAIN) q9_sleep(2);
        else if(n<=0) break;
    }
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

/* Idle daemon workers share one discovery port by exclusive bind. The
 * reply echoes only a nonce. The client still authenticates the host. */
static void discover(int *path)
{
    if(*path<0) {
        int fd=q9_socket(Q9_SOCK_DGRAM);
        if(fd<0) return;
        if(q9_bind(fd,UINT32_MAX,2222)) { q9_close(fd);return; }
        *path=fd;
    }
    struct q9_datagram packet;
    int rc=q9_getstat(*path,Q9_SS_RECVFROM,&packet);
    if(rc==-Q9_ERR_EAGAIN) return;
    if(rc<0) { q9_close(*path);*path=-1;return; }
    if(q9_be_get(packet.port,2)<1024) return;
    unsigned len=q9_be_get(packet.length,2);
    if(len==40 && equal(packet.data,"Q9SSH?02",8)) {
        /* Select by public identity without broadcasting a stable identifier.
         * Only the SSH handshake authenticates the peer. */
        static byte material[16+Q9_SSH_KEY_MAX],keys[Q9_SSH_KEYS_LIST];
        byte hash[32];
        const byte *blob;
        unsigned n,offset=0,size=(unsigned)load_keys(keys,sizeof keys);
        int match=0;
        memcpy(material,packet.data+8,16);
        while(!match && q9_ssh_key_next(keys,size,&offset,&blob,&n)) {
            memcpy(material+16,blob,n);
            match=!wc_Sha256Hash(material,n+16,hash) && equal(hash,packet.data+24,16);
        }
        if(!match) return;
    } else if(len!=24 || !equal(packet.data,"Q9SSH?01",8)) return;
    packet.data[5]='!';
    q9_setstat(*path,Q9_SS_SENDTO,&packet);
}

static int session(int fd,int resident)
{
    int discovery=-1;
    for(unsigned i=0;resident || i<3000;i++) {
        socket_fd=q9_accept(fd);
        if(socket_fd!=-Q9_ERR_EAGAIN) break;
        if(resident && !(i%(discovery<0?50:10))) discover(&discovery);
        q9_sleep(2);
    }
    if(discovery>=0) q9_close(discovery);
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

#ifndef Q9_SSH_STARTUP
#define Q9_SSH_STARTUP "q9ssh daemon &\r"
#endif
static int startup(int enable)
{
    int changed;
    int rc=startup_line(enable,Q9_SSH_STARTUP,received,&changed);
    if(changed) q9_putln(1,enable?"SSH startup enabled":"SSH startup disabled");
    return rc;
}

static int run(const char *arg,unsigned n)
{
    if(n==6 && equal(arg,"keygen",6)) return q9_ssh_identity(1);
    if(n==6 && equal(arg,"pubkey",6)) return q9_ssh_identity(0);
    if(n>=8 && equal(arg,"connect ",8)) return q9_ssh_client(arg+8,n-8);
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

static int usage(void)
{
    q9_putln(1,"Usage: q9ssh [daemon|enable|disable|keygen|pubkey]");
    q9_putln(1,"       q9ssh connect [-w] host");
    q9_putln(1,"       q9ssh connect [-w] IPv4 port user SHA256:fingerprint");
    q9_putln(1,"With no arguments, serve one SSH connection.");
    return 0;
}

#include "../common/entropy.h"
#ifdef Q9_NATIVE_SSH
int32_t q9_main_native(const char *arg,uint32_t n)
{
    if(q9_help_requested(arg,n)) return usage();
    while(n && (!arg[n-1] || arg[n-1]=='\r' || arg[n-1]==' ')) n--;
    if(n>=8 && equal(arg,"connect ",8)) return q9_ssh_client(arg+8,n-8);
    if(!q9_is_system_user()) return Q9_ERR_PERMIT;
    if(n==6 && equal(arg,"enable",6)) return startup(1);
    if(n==7 && equal(arg,"disable",7)) return startup(0);
    return run(arg,n);
}
#else
int32_t q9_main(void *state,const Q9X_ForkParam *fp)
{
    (void)state;
    if(!fp) return Q9_ERR_PARAM;
    unsigned n=0;
    const char *arg=fp->params;
    if(q9_help_requested(arg,fp->param_size)) return usage();
    if(!arg && fp->param_size) return Q9_ERR_PARAM;
    while(n<fp->param_size && arg[n] && arg[n]!='\r') n++;
    while(n && arg[n-1]==' ') n--;
    int outbound=n>=8 && equal(arg,"connect ",8);
    if(fp->owner && !outbound) return Q9_ERR_PERMIT;
    if(outbound) {
        const void *driver=NULL,*descriptor=NULL;
        int rc=require(Q9_RNG_DRIVER,"/dd/MODULES/" Q9_RNG_DRIVER,0xe01,&driver);
        if(!rc) rc=require("rng","/dd/MODULES/rng",0xf00,&descriptor);
        int result=rc?-rc:q9_ssh_client(arg+8,n-8);
        if(descriptor) q9_unlink(descriptor);
        if(driver) q9_unlink(driver);
        return result;
    }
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
#endif
