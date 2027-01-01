#include "q9help.h"
#include "q9query_wait.h"
#include "../common/socket.h"
#include "q9socket.h"
#include "q9io_abi.h"
#include "q9wifi_profile.h"
#include "q9wifi_files.h"
#include "q9wifi_scan.h"

static int read_profile(uint8_t *record)
{
    int file=q9_open(Q9_WIFI_NATIVE_PATH,Q9_READ);
    if(file==-Q9_ERR_PNNF) file=q9_open(Q9_WIFI_FORMER_PATH,Q9_READ);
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
enum { TICKS_PER_SECOND=100, RADIO_ATTEMPTS=3, RADIO_PAUSE=TICKS_PER_SECOND };
/* The radio does not always come up at the first power cycle. */
static int start_radio(int fd)
{
    int rc=-Q9_ERR_NOTRDY;
    for(unsigned i=0;i<RADIO_ATTEMPTS;i++) {
        if(i) q9_sleep(RADIO_PAUSE);
        rc=send_firmware(fd,"/dd/" Q9_43456_FW,Q9_43456_FW_SIZE,0);
        if(!rc) rc=send_firmware(fd,"/dd/" Q9_43456_NV,Q9_43456_NV_SIZE,Q9_43456_FW_SIZE);
        if(!rc) rc=send_firmware(fd,"/dd/" Q9_43456_CLM,Q9_43456_CLM_SIZE,Q9_43456_FW_SIZE+Q9_43456_NV_SIZE);
        /* Only a radio failure is worth another try, not a missing file. */
        if(rc!=-Q9_ERR_NOTRDY) break;
    }
    if(rc==-Q9_ERR_NOTRDY) q9_putln(2,"Wi-Fi radio did not start");
    return rc;
}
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
    rc=automatic?start_radio(fd):q9_power(7);
    if(rc) goto done;
    if(!save) {
        rc=wifi_request(fd,Q9_SS_WIFI_PROFILE,record);
        if(rc) q9_putln(2,"Wi-Fi not connected yet, Q9 keeps trying in the background");
        else q9_putln(1,"Wi-Fi connected");
        goto done;
    }
    rc=q9_getstat(fd,Q9_SS_WIFI_PROFILE,record);
    if(rc<0) goto done;
    (void)q9_makdir(Q9_NETWORK_DIR,Q9_WRITE,Q9A_PERM_DEFAULT); /* may exist, create reports the rest */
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

/* One line of output with columns. */
struct text { char bytes[128];unsigned size; };
static void add(struct text *t,char c)
{
    if(t->size<sizeof t->bytes-1) t->bytes[t->size++]=c;
}
static void adds(struct text *t,const char *s) { while(*s) add(t,*s++); }
static void column(struct text *t,unsigned at) { while(t->size<at) add(t,' '); }
static void number(struct text *t,unsigned value,unsigned width)
{
    char digits[10];
    unsigned n=0;
    do digits[n++]=(char)('0'+value%10); while(value/=10);
    while(width>n) { add(t,' ');width--; }
    while(n) add(t,digits[--n]);
}
static void print(struct text *t)
{
    t->bytes[t->size]=0;
    q9_putln(1,t->bytes);
    t->size=0;
}
/* Length of the printable UTF-8 character at p, zero for anything else. A
 * network name comes from strangers and must not control the terminal. */
static unsigned printable(const uint8_t *p,unsigned n)
{
    if(p[0]<0x80) return p[0]>=' ' && p[0]!=0x7f;
    unsigned size=p[0]>=0xc2 && p[0]<0xe0?2:p[0]>=0xe0 && p[0]<0xf0?3:p[0]>=0xf0 && p[0]<0xf5?4:0;
    if(!size || size>n) return 0;
    for(unsigned i=1;i<size;i++) if((p[i]&0xc0)!=0x80) return 0;
    if(p[0]==0xc2 && p[1]<0xa0) return 0; /* control characters */
    if((p[0]==0xe0 && p[1]<0xa0) || (p[0]==0xf0 && p[1]<0x90) ||
       (p[0]==0xed && p[1]>=0xa0) || (p[0]==0xf4 && p[1]>=0x90)) return 0;
    if(p[0]==0xe2 && ((p[1]==0x80 && ((p[2]>=0x8b && p[2]<=0x8f) || (p[2]>=0xa8 && p[2]<=0xae))) ||
                      (p[1]==0x81 && p[2]>=0xa0))) return 0; /* invisible or changes direction */
    return size;
}
static void add_name(struct text *t,const uint8_t *name,unsigned n)
{
    unsigned zero=0;
    while(zero<n && !name[zero]) zero++;
    if(zero==n) { adds(t,"(hidden)");return; }
    while(n) {
        unsigned size=printable(name,n);
        if(!size) { add(t,'?');size=1; }
        else for(unsigned i=0;i<size;i++) add(t,(char)name[i]);
        name+=size;n-=size;
    }
}
static void add_security(struct text *t,unsigned flags)
{
    static const struct { unsigned flag;const char *name; } kinds[]={
        {Q9_WIFI_WPA,"WPA"},{Q9_WIFI_WPA2,"WPA2"},{Q9_WIFI_WPA3,"WPA3"}};
    unsigned any=0;
    for(unsigned i=0;i<sizeof kinds/sizeof *kinds;i++) if(flags&kinds[i].flag) {
        if(any++) add(t,'/');
        adds(t,kinds[i].name);
    }
    if(!any) adds(t,flags&Q9_WIFI_PRIVATE?"WEP":"open");
    if(flags&Q9_WIFI_LOGIN) adds(t," login");
}
enum { COLUMN_CHANNEL=11, COLUMN_POINT=20, COLUMN_SECURITY=39, COLUMN_NAME=54 };
static void print_network(const struct q9_wifi_network *w)
{
    static const char hex[]="0123456789abcdef";
    struct text t={.size=0};
    adds(&t,w->flags&Q9_WIFI_CURRENT?"* ":"  ");
    int signal=w->rssi;
    add(&t,signal<0?'-':' ');
    number(&t,(unsigned)(signal<0?-signal:signal),0);
    adds(&t," dBm");
    column(&t,COLUMN_CHANNEL);
    number(&t,w->channel,7);
    column(&t,COLUMN_POINT);
    for(unsigned i=0;i<sizeof w->bssid;i++) {
        if(i) add(&t,':');
        add(&t,hex[w->bssid[i]>>4]);add(&t,hex[w->bssid[i]&15]);
    }
    column(&t,COLUMN_SECURITY);
    add_security(&t,w->flags);
    column(&t,COLUMN_NAME);
    add_name(&t,w->ssid,w->length<=sizeof w->ssid?w->length:0);
    print(&t);
}
/* Start the survey and wait for it. A radio that is joining is only busy. */
static int survey(int fd,struct q9_wifi_scan *page)
{
    enum { POLLS=2500, BUSY_SECONDS=25 };
    unsigned polls=0,busy=0;
    for(;;) {
        int rc=q9_setstat(fd,Q9_SS_WIFI_SCAN,page);
        if(rc==-Q9_ERR_EAGAIN) {
            if(++polls>POLLS || q9_sleep(2)<0) return -Q9_WIFI_SCAN_FAILED;
        } else if(rc==-Q9_ERR_EVBUSY) {
            if(!busy) q9_putln(1,"The Wi-Fi radio is busy, waiting...");
            if(++busy>BUSY_SECONDS || q9_sleep(TICKS_PER_SECOND)<0) return rc;
        } else return rc;
    }
}
static int wifi_scan(int fd)
{
    struct q9_wifi_scan page={0};
    q9_putln(1,"Searching for Wi-Fi networks...");
    int rc=survey(fd,&page);
    if(rc==-Q9_ERR_NOTRDY) {
        q9_putln(1,"Starting the Wi-Fi radio...");
        rc=start_radio(fd);
        if(rc==-Q9_ERR_PERMIT) q9_putln(2,"Only the superuser can start the Wi-Fi radio");
        if(rc) return rc;
        rc=survey(fd,&page);
    }
    if(rc) {
        q9_putln(2,rc==-Q9_ERR_EVBUSY?"The Wi-Fi radio is still busy, try again later":"Wi-Fi search failed");
        return rc;
    }
    unsigned shown=0,current=0,overflow=0;
    for(;;) {
        rc=q9_getstat(fd,Q9_SS_WIFI_SCAN,&page);
        if(rc<0) { q9_putln(2,"Wi-Fi search failed");return rc; }
        if(!page.count || page.count>Q9_WIFI_PAGE) break;
        if(!shown) q9_putln(1,"  Signal   Channel  Access point       Security       Name");
        for(unsigned i=0;i<page.count;i++) {
            print_network(&page.network[i]);
            current|=page.network[i].flags&Q9_WIFI_CURRENT;
        }
        shown+=page.count;
        overflow=page.overflow;
    }
    if(!shown) { q9_putln(1,"No Wi-Fi network in range");return 0; }
    struct text t={.size=0};
    number(&t,shown,0);
    adds(&t,shown==1?" access point":" access points");
    if(overflow) adds(&t,", weaker ones not shown");
    if(current) adds(&t,", * = connected");
    print(&t);
    return 0;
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
    /* One query at a time: let another program finish its own. */
    enum { BUSY_POLLS=500 };
    int n;
    for(unsigned i=0;(n=q9_write(fd,j,sizeof *j))==-Q9_ERR_EVBUSY && i<BUSY_POLLS;i++)
        if(q9_sleep(2)<0) break;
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
static void usage(uint32_t fd)
{
#if Q9A_COMMAND == -31
    q9_putln(fd,"Usage: wifiprobe\r\nPurpose: Probe the Wi-Fi radio.");
#elif Q9A_COMMAND == -32
    q9_putln(fd,"Usage: wifijoin [save|auto]\r\nPurpose: Join Wi-Fi using local or saved credentials.");
#elif Q9A_COMMAND == -33
    q9_putln(fd,"Usage: ping [-c count] [host]\r\nPurpose: Check reachability. Defaults to four requests to the gateway.");
#elif Q9A_COMMAND == -34
    q9_putln(fd,"Usage: netstat [-i|-s]\r\nOptions: -i interface address, -s counters");
#elif Q9A_COMMAND == -35
    q9_putln(fd,"Usage: dnslookup hostname");
#elif Q9A_COMMAND == -39
    q9_putln(fd,"Usage: tcpcheck host");
#elif Q9A_COMMAND == -42
    q9_putln(fd,"Usage: wifiscan\r\nPurpose: List the Wi-Fi networks in range, strongest first.");
#endif
}
enum { PING_COUNT=4, PING_LIMIT=9999, ECHO_HEADER=8, ECHO_DATA=8 };
static void add_address(struct text *t,uint32_t address)
{
    for(int shift=24;shift>=0;shift-=8) {
        number(t,address>>shift&255,0);
        if(shift) add(t,'.');
    }
}
/* [-c count] [host]. Returns zero for anything else. */
static int ping_arguments(const char **args,unsigned *n,unsigned *count)
{
    const char *p=*args;
    unsigned left=*n;
    *count=PING_COUNT;
    if(left>=2 && p[0]=='-') {
        if(p[1]!='c') return 0;
        p+=2;left-=2;
        while(left && *p==' ') { p++;left--; }
        unsigned value=0,digits=0;
        for(;left && *p>='0' && *p<='9';p++,left--,digits++)
            if((value=value*10+(unsigned)(*p-'0'))>PING_LIMIT) return 0;
        if(!digits || !value || (left && *p!=' ')) return 0;
        while(left && *p==' ') { p++;left--; }
        *count=value;
    }
    if(left && *p=='-') return 0;
    for(unsigned i=0;i<left;i++) if(p[i]==' ') return 0;
    *args=p;*n=left;
    return 1;
}
static void ping_summary(uint32_t address,unsigned sent,unsigned received,
                         uint32_t least,uint32_t sum,uint32_t most)
{
    struct text t={.size=0};
    print(&t);
    adds(&t,"--- ");add_address(&t,address);adds(&t," ping statistics ---");print(&t);
    number(&t,sent,0);adds(&t," packets transmitted, ");
    number(&t,received,0);adds(&t," received, ");
    number(&t,(sent-received)*100/sent,0);adds(&t,"% packet loss");print(&t);
    if(!received) return;
    adds(&t,"round-trip min/avg/max = ");
    number(&t,least,0);add(&t,'/');
    number(&t,(sum+received/2)/received,0);add(&t,'/');
    number(&t,most,0);adds(&t," ms");print(&t);
}
static int ping(int fd,const char *args,unsigned n)
{
    struct q9_net_job j={0};
    struct text t={.size=0};
    unsigned count,received=0;
    uint32_t least=UINT32_MAX,most=0,sum=0;
    if(!ping_arguments(&args,&n,&count) || n>253) { usage(2);return Q9_ERR_PARAM; }
    j.op=NET_IFINFO;
    int rc=query(fd,&j);
    if(rc) { q9_putln(2,"Network unavailable");return rc; }
    const struct q9_socket_info *info=(void *)j.bytes;
    uint32_t own=q9_be_get(info->address,4),address=q9_be_get(info->gateway,4);
    adds(&t,"PING ");
    if(n) {
        j=(struct q9_net_job){.op=Q9_RESOLVE,.length=n};
        for(unsigned i=0;i<n;i++) j.bytes[i]=(uint8_t)args[i];
        rc=query(fd,&j);
        if(rc) { q9_putln(2,"Host lookup failed");return rc; }
        address=j.address;
        /* A long name must not push the address out of the line. */
        enum { NAME_SHOWN=64 };
        for(unsigned i=0;i<n && i<NAME_SHOWN;i++) add(&t,args[i]>' ' && args[i]<127?args[i]:'?');
        if(n>NAME_SHOWN) adds(&t,"...");
    } else adds(&t,"gateway");
    if(address==own) { q9_putln(2,"That is the address of this computer");return Q9_ERR_PARAM; }
    adds(&t," (");add_address(&t,address);adds(&t,"): ");
    number(&t,ECHO_DATA,0);adds(&t," data bytes");print(&t);
    for(unsigned i=1;i<=count;i++) {
        if(i>1 && q9_sleep(TICKS_PER_SECOND)<0) { count=i-1;break; }
        /* A nonzero length asks for one request without a hidden retry. */
        j=(struct q9_net_job){.owner=Q9_PING_OFFLINE,.op=Q9_ECHO_HOST,.address=address,.length=1};
        rc=query(fd,&j);
        if(rc) {
            adds(&t,j.owner==Q9_PING_TIMEOUT?"Request timeout for icmp_seq=":"Network unavailable for icmp_seq=");
            number(&t,i,0);print(&t);
            continue;
        }
        received++;sum+=j.rtt;
        if(j.rtt<least) least=j.rtt;
        if(j.rtt>most) most=j.rtt;
        number(&t,ECHO_HEADER+ECHO_DATA,0);adds(&t," bytes from ");add_address(&t,address);
        adds(&t,": icmp_seq=");number(&t,i,0);
        if(j.length) { adds(&t," ttl=");number(&t,j.bytes[0],0); }
        adds(&t," time=");number(&t,j.rtt,0);adds(&t," ms");print(&t);
    }
    ping_summary(address,count,received,least,sum,most);
    return received?0:Q9_ERR_NOTRDY;
}
static int run(int fd,const char *args,unsigned n)
{
    struct q9_net_job j={0};
    while(n && (!args[n-1] || args[n-1]==13 || args[n-1]==' ')) n--;
    if(Q9A_COMMAND==-33) return ping(fd,args,n);
    if(Q9A_COMMAND==-42) {
        if(n) { usage(2);return Q9_ERR_PARAM; }
        int rc=wifi_scan(fd);
        return rc<0?-rc:rc;
    }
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
    } else if(Q9A_COMMAND==-35 || Q9A_COMMAND==-39) return Q9_ERR_PARAM;
    j.op=Q9_GATEWAY;
    int rc=query(fd,&j);
    if(rc) { q9_putln(2,"Network unavailable or echo timed out");return rc; }
    if(automatic) return 0;
    if(Q9A_COMMAND==-32) q9_putln(1,"DHCP ACK, netip ready");
    q9_puts(1,"Gateway reply in ");q9_putu32(1,j.rtt);q9_putln(1," ms");
    return 0;
}
int32_t q9_main_native(const char *args,uint32_t n)
{
    if (q9_help_requested(args, n)) {
        usage(1);
        return 0;
    }
    int fd=q9_open("/net",Q9_UPDATE);
    if(fd<0) { q9_putln(2,"Cannot open /net");return -fd; }
    int rc=run(fd,args,n);
    q9_close(fd);
    return rc;
}
