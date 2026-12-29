#include "q9help.h"
#include "q9query_wait.h"
#include "../common/socket.h"
#include "q9socket.h"
#include "q9io_abi.h"
#include "q9wifi_profile.h"
#include "q9wifi_files.h"

static int read_profile(uint8_t *record)
{
    int file=q9_open(Q9_WIFI_NATIVE_PATH,Q9_READ);
    if(file<0) return file;
    int n=q9_read(file,record,Q9_PROFILE_SIZE+1);
    int rc=q9_close(file);
    return n==Q9_PROFILE_SIZE?rc:-Q9_ERR_PARAM;
}

/* Drivers can return EAGAIN while they own a bounded portion of the
 * operation. Keep the record unchanged and yield to other processes. */
static int wifi_request(int fd,unsigned code,void *record)
{
    for(unsigned retry=0;;retry++) {
        int rc=q9_setstat(fd,code,record);
        if(rc!=-Q9_ERR_EAGAIN) return rc;
        if(retry>=2500 || q9_sleep(2)<0) return -Q9_ERR_NOTRDY;
    }
}

static int send_firmware(int fd,const char *name,unsigned size,unsigned offset)
{
    int file=q9_open(name,Q9_READ);
    if(file<0) return file;
    unsigned actual=0;
    int rc=q9_getstat(file,Q9A_SS_SIZE,&actual);
    if(!rc && actual!=size) rc=-Q9_ERR_PARAM;
    struct q9_wifi_chunk chunk={0};
    while(!rc && size) {
        unsigned n=size>sizeof chunk.bytes?sizeof chunk.bytes:size;
        chunk.offset=offset;chunk.length=n;
        if(q9_read(file,chunk.bytes,n)!=(int)n) rc=-Q9_ERR_NOTRDY;
        else rc=wifi_request(fd,Q9_SS_WIFI_CHUNK,&chunk);
        offset+=n;size-=n;
    }
    int closed=q9_close(file);
    return rc?rc:closed;
}
enum { RADIO_ATTEMPTS=3, RADIO_PAUSE=100 };
static int wifi_join(int fd,int save,int automatic)
{
    uint8_t record[Q9_PROFILE_SIZE+1]={0},check[Q9_PROFILE_SIZE+1]={0};
    int rc=read_profile(record);
    if(rc==-Q9_ERR_PNNF && !save && !automatic) {
        rc=q9_power(6);
        goto done;
    }
    if(save && !rc) { rc=-Q9_ERR_CEF;goto done; }
    if(rc && !(save && rc==-Q9_ERR_PNNF)) goto done;
    if(automatic) {
        /* The radio does not always come up at the first power cycle. */
        for(unsigned i=0;i<RADIO_ATTEMPTS;i++) {
            if(i) q9_sleep(RADIO_PAUSE);
            rc=send_firmware(fd,"/dd/" Q9_43456_FW,Q9_43456_FW_SIZE,0);
            if(!rc) rc=send_firmware(fd,"/dd/" Q9_43456_NV,Q9_43456_NV_SIZE,Q9_43456_FW_SIZE);
            if(!rc) rc=send_firmware(fd,"/dd/" Q9_43456_CLM,Q9_43456_CLM_SIZE,Q9_43456_FW_SIZE+Q9_43456_NV_SIZE);
            /* Only a radio failure is worth another try, not a missing file. */
            if(rc!=-Q9_ERR_NOTRDY) break;
        }
        if(rc==-Q9_ERR_NOTRDY) q9_putln(2,"Wi-Fi radio did not start");
    } else rc=q9_power(7);
    if(rc) goto done;
    if(!save) {
        rc=wifi_request(fd,Q9_SS_WIFI_PROFILE,record);
        if(rc) q9_putln(2,"Wi-Fi not connected yet, Q9 keeps trying in the background");
        else q9_putln(1,"Wi-Fi connected");
        goto done;
    }
    rc=q9_getstat(fd,Q9_SS_WIFI_PROFILE,record);
    if(rc<0) goto done;
    int file=q9_create(Q9_WIFI_NATIVE_PATH,Q9_WRITE|Q9A_MODE_EXCL,3);
    if(file<0) { rc=file;goto done; }
    int n=q9_write(file,record,Q9_PROFILE_SIZE);
    rc=q9_close(file);
    if(n!=Q9_PROFILE_SIZE || rc || read_profile(check)) { rc=-Q9_ERR_NOTRDY;goto done; }
    unsigned diff=0;
    for(unsigned i=0;i<Q9_PROFILE_SIZE;i++) diff|=check[i]^record[i];
    if(diff) { rc=-Q9_ERR_NOTRDY;goto done; }
    q9_putln(1,"Wi-Fi profile saved and verified");
done:
    q9_clear_private(record,sizeof record);
    q9_clear_private(check,sizeof check);
    return rc;
}

/* Exercise the public socket path. Only the HTTP status prefix is inspected. */
static int check_http(int fd,uint32_t address,const char *host,unsigned n)
{
    char request[340]="HEAD / HTTP/1.0\r\nHost: ";
    const char tail[]="\r\nConnection: close\r\n\r\n";
    unsigned len=q9_strlen(request),sent=0,used=0;
    for(unsigned i=0;i<n;i++) {
        if(host[i]<33 || host[i]>126) return Q9_ERR_PARAM;
        request[len++]=host[i];
    }
    for(unsigned i=0;i<sizeof tail-1;i++) request[len++]=tail[i];
    int rc=q9_connect(fd,address,80);
    if(rc<0) return -rc;
    char response[13];
    for(unsigned i=0;i<1500;i++) {
        struct q9_socket_info status;
        rc=q9_getstat(fd,Q9_SS_POLL,&status);
        if(rc<0) return -rc;
        if(status.flags&Q9_SOCK_ERROR) break;
        if(sent<len && (status.flags&Q9_SOCK_WRITABLE)) {
            rc=q9_write(fd,request+sent,len-sent);
            if(rc<0 && rc!=-Q9_ERR_EAGAIN) return -rc;
            if(rc>0) sent+=rc;
        }
        if(status.flags&Q9_SOCK_READABLE) {
            rc=q9_read(fd,response+used,sizeof response-used);
            if(rc<0 && rc!=-Q9_ERR_EAGAIN) return -rc;
            if(rc>0) used+=rc;
            if(used==sizeof response) {
                const char prefix[]="HTTP/1.";
                for(unsigned k=0;k<7;k++) if(response[k]!=prefix[k]) return Q9_ERR_NOTRDY;
                if((response[7]!='0' && response[7]!='1') || response[8]!=' ' ||
                   response[9]<'1' || response[9]>'5' || response[12]!=' ') return Q9_ERR_NOTRDY;
                for(unsigned k=10;k<12;k++) if(response[k]<'0' || response[k]>'9') return Q9_ERR_NOTRDY;
                q9_putln(1,"TCP HTTP reply verified");
                return 0;
            }
        }
        if(q9_sleep(2)<0) break;
    }
    return Q9_ERR_NOTRDY;
}
static int query(int fd,struct q9_net_job *j)
{
    int n=q9_write(fd,j,sizeof *j);
    if(n!=sizeof *j) return n<0?-n:Q9_ERR_NOTRDY;
    for(unsigned i=0;;i++) {
        n=q9_read(fd,j,sizeof *j);
        if(n!=sizeof *j) return n<0?-n:Q9_ERR_NOTRDY;
        if(j->owner==Q9_PING_DONE) return 0;
        if(!q9_query_wait(j->owner,i)) break;
    }
    return Q9_ERR_NOTRDY;
}
static void put_address(const char *label,const uint8_t *address)
{
    q9_puts(1,label);
    for(unsigned i=0;i<4;i++) {
        if(i) q9_puts(1,".");
        q9_putu32(1,address[i]);
    }
    q9_putln(1,"");
}
static int run(int fd,const char *args,unsigned n)
{
    struct q9_net_job j={0};
    while(n && (!args[n-1] || args[n-1]==13 || args[n-1]==' ')) n--;
    int automatic=0;
    if(Q9A_COMMAND==-31 || Q9A_COMMAND==-32) {
        automatic=Q9A_COMMAND==-32 && n==4 && args[0]=='a' && args[1]=='u' &&
                      args[2]=='t' && args[3]=='o';
        if(n && !automatic && (Q9A_COMMAND==-31 || n!=4 || args[0]!='s' || args[1]!='a' ||
                 args[2]!='v' || args[3]!='e')) return Q9_ERR_PARAM;
        int rc=Q9A_COMMAND==-31?q9_power(5):wifi_join(fd,n!=0 && !automatic,automatic);
        if(rc || Q9A_COMMAND==-31) return rc<0?-rc:rc;
        n=0;
    }
    if(Q9A_COMMAND==-34) {
        if(n==2 && args[0]=='-' && args[1]=='i') {
            j.op=NET_IFINFO;
            int rc=query(fd,&j);
            if(rc) { q9_putln(2,"Not connected");return rc; }
            const struct q9_socket_info *s=(void *)j.bytes;
            put_address("IPv4 ",s->address);
            put_address("Mask ",s->mask);
            put_address("Gateway ",s->gateway);
            return 0;
        }
        if(n && (n!=2 || args[0]!='-' || args[1]!='s')) return Q9_ERR_PARAM;
        j.op=NET_STATS;
        int rc=query(fd,&j);
        if(rc) return rc;
        const struct q9_socket_stats *s=(void *)j.bytes;
        q9_puts(1,"Frames RX ");q9_putu32(1,q9_be_get(s->rx,4));
        q9_puts(1," TX ");q9_putu32(1,q9_be_get(s->tx,4));
        q9_puts(1," drops ");q9_putu32(1,q9_be_get(s->drops,4));
        q9_puts(1," retransmits ");q9_putu32(1,q9_be_get(s->retransmits,4));q9_putln(1,"");
        return 0;
    }
    if(n) {
        if(n>253) return Q9_ERR_PARAM;
        j.op=Q9_RESOLVE;j.length=n;
        for(unsigned i=0;i<n;i++) j.bytes[i]=args[i];
        int rc=query(fd,&j);
        if(rc) { q9_putln(2,"Host lookup failed");return rc; }
        if(Q9A_COMMAND==-35) { q9_putln(1,"DNS lookup succeeded");return 0; }
        if(Q9A_COMMAND==-39) {
            int stream=q9_socket(Q9_SOCK_STREAM);
            if(stream<0) { q9_putln(2,"Socket open failed");return -stream; }
            rc=check_http(stream,j.address,args,n);
            q9_close(stream);
            if(rc) q9_putln(2,"TCP check failed");
            return rc;
        }
        j.op=Q9_ECHO_HOST;
    } else if(Q9A_COMMAND==-35 || Q9A_COMMAND==-39) return Q9_ERR_PARAM;
    else j.op=Q9_GATEWAY;
    int rc=query(fd,&j);
    if(rc) { q9_putln(2,"Network unavailable or echo timed out");return rc; }
    if(automatic) return 0;
    if(Q9A_COMMAND==-32) q9_putln(1,"DHCP ACK, netip ready");
    q9_puts(1,n?"Host reply in ":"Gateway reply in ");q9_putu32(1,j.rtt);q9_putln(1," ms");
    return 0;
}
int32_t q9_main_native(const char *args,uint32_t n)
{
    if (q9_help_requested(args, n)) {
#if Q9A_COMMAND == -31
        q9_putln(1,"Usage: wifiprobe\rPurpose: Probe the Wi-Fi radio.");
#elif Q9A_COMMAND == -32
        q9_putln(1,"Usage: wifijoin [save|auto]\rPurpose: Join Wi-Fi using local or saved credentials.");
#elif Q9A_COMMAND == -33
        q9_putln(1,"Usage: ping [host]\rPurpose: Check reachability. Defaults to the gateway.");
#elif Q9A_COMMAND == -34
        q9_putln(1,"Usage: netstat [-i|-s]\rOptions: -i interface address, -s counters");
#elif Q9A_COMMAND == -35
        q9_putln(1,"Usage: dnslookup hostname");
#elif Q9A_COMMAND == -39
        q9_putln(1,"Usage: tcpcheck host");
#endif
        return 0;
    }
    int fd=q9_open("/net",Q9_UPDATE);
    if(fd<0) { q9_putln(2,"Cannot open /net");return -fd; }
    int rc=run(fd,args,n);
    q9_close(fd);
    return rc;
}
