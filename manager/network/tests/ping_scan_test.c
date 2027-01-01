/* Output, arguments and results of ping and wifiscan. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define Q9A_COMMAND (-33)
#include "../native/command.c"
enum { ADDRESS=0xc0000202U, GATEWAY=0xc0000201U, OWN=0xc0000203U };
static char out[8192];
static unsigned used,sent,sleeps,refused,busy,uploads;
static const char *plan; /* one letter per echo: . reply, t timeout, o offline, r refused */
static struct q9_net_job pending;
static struct q9_wifi_network air[25];
static unsigned networks,next,polls;
static int start_code,after_upload;

void q9_puts(uint32_t fd,const char *s)
{
    (void)fd;
    unsigned n=strlen(s);
    assert(used+n<sizeof out);
    memcpy(out+used,s,n+1);used+=n;
}
void q9_putln(uint32_t fd,const char *s) { q9_puts(fd,s);q9_puts(fd,"\n"); }
void q9_putu32(uint32_t fd,uint32_t value) { char b[12];snprintf(b,sizeof b,"%u",(unsigned)value);q9_puts(fd,b); }
int32_t q9_sleep(uint32_t ticks) { if(ticks==TICKS_PER_SECOND) sleeps++;return 0; }
int32_t q9_power(uint32_t op) { (void)op;assert(0);return -1; }
int32_t q9_create(const char *name,uint16_t mode,uint32_t perm) { (void)name;(void)mode;(void)perm;assert(0);return -1; }
static unsigned size;
int32_t q9_open(const char *name,uint16_t mode)
{
    assert(mode==Q9_READ);
    size=!strcmp(name,"/dd/" Q9_43456_FW)?Q9_43456_FW_SIZE:!strcmp(name,"/dd/" Q9_43456_NV)?Q9_43456_NV_SIZE:Q9_43456_CLM_SIZE;
    return 7;
}
int32_t q9_close(uint32_t fd) { assert(fd==7);uploads++;start_code=after_upload;return 0; }
int32_t q9_write(uint32_t fd,const void *buf,uint32_t len)
{
    assert(fd==4 && len==sizeof pending);
    if(busy) { busy--;return -Q9_ERR_EVBUSY; }
    memcpy(&pending,buf,len);
    if(pending.op==Q9_ECHO_HOST && plan[sent]=='r') { sent++;return -Q9_ERR_NOTRDY; }
    return len;
}
int32_t q9_read(uint32_t fd,void *buf,uint32_t len)
{
    if(fd==7) { memset(buf,1,len);return len; }
    struct q9_net_job *j=buf;
    assert(fd==4 && len==sizeof *j);
    *j=pending;
    j->owner=Q9_PING_DONE;
    if(j->op==NET_IFINFO) {
        struct q9_socket_info info={.version=1};
        q9_be_put(info.address,4,OWN);q9_be_put(info.gateway,4,GATEWAY);
        memcpy(j->bytes,&info,sizeof info);
        if(refused) j->owner=Q9_PING_OFFLINE;
    } else if(j->op==Q9_RESOLVE) {
        assert(j->length==strlen((char *)j->bytes));
        if(!strcmp((char *)j->bytes,"nowhere")) j->owner=Q9_PING_TIMEOUT;
        j->address=!strcmp((char *)j->bytes,"self")?(uint32_t)OWN:(uint32_t)ADDRESS;
    } else {
        assert(j->op==Q9_ECHO_HOST && j->length==1);
        char step=plan[sent++];
        assert(step);
        if(step=='.') { j->bytes[0]=57;j->rtt=sent*3; }
        else j->owner=step=='t'?Q9_PING_TIMEOUT:Q9_PING_OFFLINE;
    }
    return len;
}
int32_t q9_setstat(uint32_t fd,uint16_t code,const void *buf)
{
    (void)buf;
    assert(fd==4);
    if(code==Q9_SS_WIFI_CHUNK) return 0;
    assert(code==Q9_SS_WIFI_SCAN);
    if(busy) { busy--;return -Q9_ERR_EVBUSY; }
    if(start_code) return start_code;
    if(polls++<3) return -Q9_ERR_EAGAIN;
    next=0;
    return 0;
}
int32_t q9_getstat(uint32_t fd,uint16_t code,void *buf)
{
    if(fd==7) { *(unsigned *)buf=size;return 0; }
    assert(fd==4 && code==Q9_SS_WIFI_SCAN);
    struct q9_wifi_scan *p=buf;
    memset(p,0,sizeof *p);
    p->total=networks;
    while(p->count<Q9_WIFI_PAGE && next<networks) p->network[p->count++]=air[next++];
    return sizeof *p;
}
static int say(const char *args,const char *steps)
{
    out[used=0]=0;
    sent=sleeps=0;plan=steps;
    return run(4,args,strlen(args));
}
static void pings(void)
{
    assert(!say("","...."));
    assert(!strcmp(out,"PING gateway (192.0.2.1): 8 data bytes\n"
        "16 bytes from 192.0.2.1: icmp_seq=1 ttl=57 time=3 ms\n"
        "16 bytes from 192.0.2.1: icmp_seq=2 ttl=57 time=6 ms\n"
        "16 bytes from 192.0.2.1: icmp_seq=3 ttl=57 time=9 ms\n"
        "16 bytes from 192.0.2.1: icmp_seq=4 ttl=57 time=12 ms\n\n"
        "--- 192.0.2.1 ping statistics ---\n"
        "4 packets transmitted, 4 received, 0% packet loss\n"
        "round-trip min/avg/max = 3/8/12 ms\n"));
    assert(sleeps==3);
    assert(!say("-c 5 example.com\r","t.or."));
    assert(strstr(out,"PING example.com (192.0.2.2): 8 data bytes\nRequest timeout for icmp_seq=1\n16 bytes"));
    assert(strstr(out,"Network unavailable for icmp_seq=3\nNetwork unavailable for icmp_seq=4\n16 bytes"));
    assert(strstr(out,"5 packets transmitted, 2 received, 60% packet loss\nround-trip min/avg/max = 6/11/15 ms\n"));
    assert(say("-c1 example.com","t")==Q9_ERR_NOTRDY && !sleeps);
    assert(strstr(out,"1 packets transmitted, 0 received, 100% packet loss\n") && !strstr(out,"min/avg/max"));
    busy=3;
    assert(!say("-c 1",".") && sent==1);
    static const char *const wrong[]={"-c","-c 0","-c x","-c 2x","-c 99999","-t 3","-c 1 -c 2","a b","host -c 2"};
    for(unsigned i=0;i<sizeof wrong/sizeof *wrong;i++) assert(say(wrong[i],"")==Q9_ERR_PARAM && !strncmp(out,"Usage: ping",11));
    assert(say("nowhere","")==Q9_ERR_NOTRDY && !strcmp(out,"Host lookup failed\n"));
    assert(say("self","")==Q9_ERR_PARAM && strstr(out,"address of this computer"));
    refused=1;
    assert(say("","")==Q9_ERR_NOTRDY && !strcmp(out,"Network unavailable\n"));
    refused=0;
    puts("PASS ping lines, losses, statistics, arguments and errors");
}
static int scan(void)
{
    out[used=0]=0;polls=sleeps=uploads=0;
    return wifi_scan(4);
}
static struct q9_wifi_network network(const char *name,int rssi,unsigned channel,unsigned flags)
{
    struct q9_wifi_network n={.bssid={0x3c,0xa6,0x2f,0,1,0xfe},.length=strlen(name),.channel=channel,.flags=flags,.rssi=rssi};
    memcpy(n.ssid,name,n.length);
    return n;
}
static void networks_shown(void)
{
    air[0]=network("Küche",-41,6,Q9_WIFI_PRIVATE|Q9_WIFI_WPA2|Q9_WIFI_CURRENT);
    air[1]=network("evil\033[2J\xc2\x9b\xe2\x80\xae\xff",-60,149,0);
    air[2]=network("",-100,13,Q9_WIFI_PRIVATE|Q9_WIFI_WPA2|Q9_WIFI_WPA3);
    air[3]=network("12345678901234567890123456789012",-90,1,Q9_WIFI_PRIVATE);
    networks=4;
    assert(!scan());
    assert(!strcmp(out,"Searching for Wi-Fi networks...\n"
        "  Signal   Channel  Access point       Security       Name\n"
        "* -41 dBm        6  3c:a6:2f:00:01:fe  WPA2           Küche\n"
        "  -60 dBm      149  3c:a6:2f:00:01:fe  open           evil?[2J??????\n"
        "  -100 dBm      13  3c:a6:2f:00:01:fe  WPA2/WPA3      (hidden)\n"
        "  -90 dBm        1  3c:a6:2f:00:01:fe  WEP            12345678901234567890123456789012\n"
        "4 access points, * = connected\n"));
    for(unsigned i=0;i<25;i++) air[i]=network("n",-50,1,0);
    networks=25;
    assert(!scan() && strstr(out,"\n25 access points\n"));
    networks=0;
    assert(!scan() && strstr(out,"No Wi-Fi network in range"));
    busy=2;
    assert(!scan() && sleeps==2 && strstr(out,"busy, waiting"));
    /* The radio is off after boot without a join. */
    start_code=-Q9_ERR_NOTRDY;
    assert(!scan() && uploads==3 && strstr(out,"Starting the Wi-Fi radio"));
    start_code=after_upload=-Q9_WIFI_SCAN_FAILED;
    assert(scan()==-Q9_WIFI_SCAN_FAILED && !uploads && strstr(out,"Wi-Fi search failed"));
    puts("PASS wifiscan table, foreign names, paging, waiting and radio start");
}
int main(void) { pings();networks_shown(); }
