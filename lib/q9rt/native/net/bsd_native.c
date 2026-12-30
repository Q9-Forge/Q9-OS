//-------------------------------------------------------------------------------------------------
// File:        bsd_native.c
//
// Description: Native side of the BSD socket library: names through /net, the clock, and the
//              fixed tables behind getservbyname and getprotobyname. The socket calls
//              themselves are shared with the parameter-block targets (paramblock/sockets.c).
// Owner:       afoe / cla
// Version:     0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-30| 0.10| Initial version                                                          | cla
// 26-12-31| 0.11| q9_time runs before the clock is set                                     | cla
//---------+-----+--------------------------------------------------------------------------+------
#include <programs/user.h>
#include "q9query_wait.h"
#include "../../../../manager/network/common/socket.h"
#include <SPF/BSD/netdb.h>

enum { BUSY_POLLS=500, NAME_LIMIT=253, STANDARD_TIME=1, TICK_RATE=100, TICK_RATE_SHIFT=16 };

//-------------------------------------------------------------------------------------------------
// Function:    q9_time
// Description: Read the clock. Before it is set, count the time since the system start, so
//              that timeouts still end.
// Parameter:   uint32_t *seconds                       seconds since 1970
//              uint32_t *ticks                         rate in the high half, tick in the low half
// Return:      int32_t                                 0 or a negative OS error
//-------------------------------------------------------------------------------------------------
int32_t q9_time(uint32_t *seconds,uint32_t *ticks)
{
    struct q9a_time now={0};
    int32_t rc=(int32_t)call(Q9A_TIME,(uintptr_t)&now,0).value;
    if(rc<0) return rc;
    if(!now.ticks) {                    /* the clock stands still until somebody sets it */
        uint64_t up=call(Q9A_TICKS,0,0).value;
        now.seconds=(uint32_t)(up/TICK_RATE);
        now.ticks=(uint32_t)TICK_RATE<<TICK_RATE_SHIFT|(uint32_t)(up%TICK_RATE);
    }
    if(seconds) *seconds=now.seconds;
    if(ticks) *ticks=now.ticks;
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:    q9_stime
// Description: Set the clock.
// Parameter:   uint32_t seconds                        seconds since 1970
// Return:      int32_t                                 0 or a negative OS error
//-------------------------------------------------------------------------------------------------
int32_t q9_stime(uint32_t seconds)
{
    int32_t rc=(int32_t)call4(Q9A_STIME,seconds,STANDARD_TIME,0,0).value;
    return rc<0?rc:0;
}

//-------------------------------------------------------------------------------------------------
// Function:    q9_native_resolve
// Description: Look up a host name. The interface answers one query at a time, so a busy
//              interface is asked again for a while.
// Parameter:   const char *name                        host name
//              unsigned length                         length of the name
//              uint32_t *address                       receives the address
// Return:      int                                     0 or a negative OS error
//-------------------------------------------------------------------------------------------------
int q9_native_resolve(const char *name,unsigned length,uint32_t *address)
{
    if(!length || length>NAME_LIMIT) return -Q9_ERR_PARAM;
    struct q9_net_job job={.op=Q9_RESOLVE,.length=length};
    memcpy(job.bytes,name,length);
    int fd=q9_open("/net",Q9_READ|Q9_WRITE);
    if(fd<0) return fd;
    int rc;
    for(unsigned i=0;(rc=q9_write(fd,&job,sizeof job))==-Q9_ERR_EVBUSY && i<BUSY_POLLS;i++)
        if(q9_sleep(2)<0) break;
    if(rc==(int)sizeof job) for(unsigned i=0;;i++) {
        rc=q9_read(fd,&job,sizeof job);
        if(rc!=(int)sizeof job) break;
        rc=-Q9_ERR_NOTRDY;
        if(job.owner==Q9_PING_DONE) { *address=job.address;rc=0;break; }
        if(!q9_query_wait(job.owner,i)) break;
    }
    q9_close(fd);
    return rc>0?-Q9_ERR_NOTRDY:rc;
}

/* Assigned numbers that the commands of this system can use. */
static const struct { char name[12],proto[4];uint16_t port; } services[]={
    {"echo","tcp",7},{"echo","udp",7},{"discard","tcp",9},{"discard","udp",9},
    {"daytime","tcp",13},{"daytime","udp",13},{"ftp-data","tcp",20},{"ftp","tcp",21},
    {"ssh","tcp",22},{"telnet","tcp",23},{"smtp","tcp",25},{"time","tcp",37},{"time","udp",37},
    {"domain","tcp",53},{"domain","udp",53},{"bootps","udp",67},{"bootpc","udp",68},
    {"tftp","udp",69},{"gopher","tcp",70},{"finger","tcp",79},{"http","tcp",80},
    {"www","tcp",80},{"pop3","tcp",110},{"sunrpc","tcp",111},{"sunrpc","udp",111},
    {"nntp","tcp",119},{"ntp","udp",123},{"imap","tcp",143},{"snmp","udp",161},
    {"irc","tcp",194},{"https","tcp",443},{"syslog","udp",514},{"printer","tcp",515},
    {"imaps","tcp",993},{"pop3s","tcp",995},{"nfs","tcp",2049},{"nfs","udp",2049}};
static const struct { char name[12];int number; } protocols[]={
    {"ip",0},{"icmp",1},{"igmp",2},{"tcp",IPPROTO_TCP},{"udp",IPPROTO_UDP},
    {"ipv6",41},{"gre",47},{"esp",50},{"ospf",89},{"sctp",132}};

//-------------------------------------------------------------------------------------------------
// Function:    getservbyname
// Description: Find the port of a service.
// Parameter:   const char *name                        service name
//              const char *proto                       "tcp", "udp" or NULL for the first match
// Return:      struct servent *                        static entry, NULL if unknown
//-------------------------------------------------------------------------------------------------
struct servent *getservbyname(const char *name,const char *proto)
{
    static struct servent found;
    static char *aliases[1];
    if(!name) return NULL;
    for(unsigned i=0;i<sizeof services/sizeof *services;i++) {
        if(!q9_strieq(name,services[i].name) || (proto && !q9_strieq(proto,services[i].proto))) continue;
        found.s_name=(char *)services[i].name;
        found.s_proto=(char *)services[i].proto;
        found.s_aliases=aliases;
        found.s_port=htons(services[i].port);
        return &found;
    }
    return NULL;
}

//-------------------------------------------------------------------------------------------------
// Function:    getprotobyname
// Description: Find the number of a protocol above IP.
// Parameter:   const char *name                        protocol name
// Return:      struct protoent *                       static entry, NULL if unknown
//-------------------------------------------------------------------------------------------------
struct protoent *getprotobyname(const char *name)
{
    static struct protoent found;
    static char *aliases[1];
    if(!name) return NULL;
    for(unsigned i=0;i<sizeof protocols/sizeof *protocols;i++) {
        if(!q9_strieq(name,protocols[i].name)) continue;
        found.p_name=(char *)protocols[i].name;
        found.p_aliases=aliases;
        found.p_proto=protocols[i].number;
        return &found;
    }
    return NULL;
}
