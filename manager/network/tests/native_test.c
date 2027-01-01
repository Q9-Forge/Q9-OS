#include <assert.h>
#include <stdio.h>
#include "q9filejob.h"
#include "q9errno.h"
#include "q9wifi_profile.h"
#include "q9wifi_files.h"
#include "q9wifi_scan.h"
#include "../common/socket.h"
#define PEER_CHECK(x) assert(x)
#include "peer.h"
#include "../common/tcp.h"
extern int64_t q9a_driver_dispatch(void *,uint64_t,uintptr_t,uintptr_t);
static uint32_t tick;
static unsigned connected=1,deaf;
static unsigned reconnects,forced,steps;
/* The radio comes back after a few steps of a scan and a join. */
static int64_t reconnect(unsigned force)
{
    if(force) { forced++;connected=deaf=0; }
    if(connected) return 0;
    reconnects++;
    if(!steps) return -1;
    if(--steps) return -Q9_ERR_EAGAIN;
    connected=1;
    return 0;
}
static int survey_result;
static unsigned survey_starts,survey_pages;
static int64_t radio(void *ctx,uint64_t op,uintptr_t a,uintptr_t n)
{
    if(op==Q9D_MILLIS) return ++tick;
    if(op==Q9D_CONNECTED) return connected;
    if(op==Q9D_RECONNECT) return reconnect(a);
    if(op==Q9D_CONTROL && n==sizeof(struct q9_wifi_scan)) { survey_starts++;return survey_result; }
    if(op==Q9D_STATUS && n==sizeof(struct q9_wifi_scan)) {
        survey_pages++;
        ((struct q9_wifi_scan *)a)->count=1;
        return 0;
    }
    if(op==Q9D_WRITE && deaf) return 0;
    if(op==Q9D_NET_MTU) return 480;
    if(op==Q9D_NET_RX_BURST) return 1;
    if(op==Q9D_STATUS && n==6) { memcpy((void *)a,(uint8_t[]){2,0,0,0,0,1},6);return 0; }
    const uint8_t *f=(void *)a;
    if(op==Q9D_WRITE && n>=54 && rd16(f+12)==0x800 && f[23]==6) {
        assert(!size && rd32(f+30)==server && rd16(f+36)==8000);
        unsigned syn=f[47]&TCP_SYN?1:0;
        unsigned offset=20+(f[46]>>4)*4;
        assert(rd16(f+16)>=offset && rd16(f+16)+14U<=n);
        unsigned len=rd16(f+16)-offset;
        if(!syn && !len) return 0;
        assert(len<=4);
        memset(pending,0,sizeof pending);
        ethernet(pending,f+6,peer,0x800);
        ip_header(pending+14,40+len,6,server,addr);
        uint8_t *t=pending+34;
        wr16(t,8000);wr16(t+2,rd16(f+34));
        wr32(t+4,100+!syn);wr32(t+8,rd32(f+38)+syn+len);
        t[12]=0x50;t[13]=TCP_ACK|(syn?TCP_SYN:0);wr16(t+14,1024);
        memcpy(t+20,f+14+offset,len);
        wr16(t+16,transport_sum(pending+14,t,20+len));
        size=54+len;
        return 0;
    }
    return simulated_peer(ctx,op,a,n);
}
static int io(unsigned path,unsigned op,struct q9_net_job *data)
{
    struct q9a_rfm_job j={.name="/net",.name_size=5,.mode=3,.path=path,.operation=op,
        .data=(void *)data,.data_size=sizeof *data};
    assert(!q9a_driver_dispatch(NULL,Q9D_FILE_JOB,(uintptr_t)&j,sizeof j) && j.done);
    return j.result;
}
static int control(unsigned path,unsigned op,unsigned code,void *param,size_t length)
{
    struct q9a_rfm_job j={.operation=op,.path=path,.argument=code,.value=length,.data=param,.data_size=length};
    assert(!q9a_driver_dispatch(NULL,Q9D_FILE_JOB,(uintptr_t)&j,sizeof j) && j.done);
    if(op==Q9R_STATUS && !j.result) assert(!j.value);
    return j.result;
}
static int wifi_control(uint32_t owner,unsigned op,unsigned code,size_t length)
{
    static uint8_t record[Q9_PROFILE_SIZE+1];
    struct q9a_rfm_job j={.operation=op,.path=3,.argument=code,.value=length,.data=record,
        .data_size=length,.owner=owner};
    assert(!q9a_driver_dispatch(NULL,Q9D_FILE_JOB,(uintptr_t)&j,sizeof j) && j.done);
    return j.result;
}
static void wifi_rights(void)
{
    const uint32_t user=0x00010001U,root=0x00000005U;
    assert(!io(3,Q9R_OPEN,NULL));
    assert(wifi_control(user,Q9R_SETSTAT,Q9_SS_WIFI_CHUNK,sizeof(struct q9_wifi_chunk))==-Q9_ERR_PERMIT);
    assert(wifi_control(user,Q9R_SETSTAT,Q9_SS_WIFI_PROFILE,Q9_PROFILE_SIZE)==-Q9_ERR_PERMIT);
    assert(wifi_control(user,Q9R_STATUS,Q9_SS_WIFI_PROFILE,Q9_PROFILE_SIZE)==-Q9_ERR_PERMIT);
    /* The superuser passes the privilege check and reaches the size check. */
    assert(wifi_control(root,Q9R_SETSTAT,Q9_SS_WIFI_CHUNK,1)==-Q9_ERR_PARAM);
    assert(wifi_control(root,Q9R_SETSTAT,Q9_SS_WIFI_PROFILE,Q9_PROFILE_SIZE+1)==-Q9_ERR_PARAM);
    assert(!io(3,Q9R_CLOSE,NULL));
    puts("PASS native Wi-Fi firmware and profile codes are superuser only");
}
static void survey_path(void)
{
    struct q9_wifi_scan page={0};
    assert(!io(3,Q9R_OPEN,NULL) && !io(4,Q9R_OPEN,NULL));
    assert(control(3,Q9R_SETSTAT,Q9_SS_WIFI_SCAN,&page,sizeof page-1)==-Q9_ERR_PARAM);
    assert(control(3,Q9R_STATUS,Q9_SS_WIFI_SCAN,&page,sizeof page)==-Q9_ERR_NOTRDY && !survey_pages);
    survey_result=-Q9_ERR_EAGAIN;
    assert(control(3,Q9R_SETSTAT,Q9_SS_WIFI_SCAN,&page,sizeof page)==-Q9_ERR_EAGAIN);
    /* One survey at a time, and no join in the middle of it. */
    assert(control(4,Q9R_SETSTAT,Q9_SS_WIFI_SCAN,&page,sizeof page)==-Q9_ERR_EVBUSY && survey_starts==1);
    uint8_t record[Q9_PROFILE_SIZE]={0};
    assert(control(4,Q9R_SETSTAT,Q9_SS_WIFI_PROFILE,record,sizeof record)==-Q9_ERR_EVBUSY);
    survey_result=0;
    assert(!control(3,Q9R_SETSTAT,Q9_SS_WIFI_SCAN,&page,sizeof page));
    assert(!control(3,Q9R_STATUS,Q9_SS_WIFI_SCAN,&page,sizeof page) && page.count==1 && survey_pages==1);
    assert(!io(3,Q9R_CLOSE,NULL));
    const int codes[][2]={{-Q9_ERR_EVBUSY,-Q9_ERR_EVBUSY},{-Q9_ERR_NOTRDY,-Q9_ERR_NOTRDY},{-1,-Q9_WIFI_SCAN_FAILED}};
    for(unsigned i=0;i<sizeof codes/sizeof *codes;i++) {
        survey_result=codes[i][0];
        assert(control(4,Q9R_SETSTAT,Q9_SS_WIFI_SCAN,&page,sizeof page)==codes[i][1]);
        assert(control(4,Q9R_STATUS,Q9_SS_WIFI_SCAN,&page,sizeof page)==-Q9_ERR_NOTRDY);
    }
    assert(!io(4,Q9R_CLOSE,NULL));
    puts("PASS native Wi-Fi survey ownership, sizes and error codes");
}
static unsigned resolve(void *ctx,unsigned path)
{
    (void)ctx;
    return path==7?2:0;
}
static void sockets(void)
{
    struct q9_socket_info a={.version=1,.size=sizeof a,.type=Q9_SOCK_STREAM};
    for(unsigned i=1;i<=2;i++) {
        assert(!io(i,Q9R_OPEN,NULL));
        assert(control(i,Q9R_SETSTAT,Q9_SS_SOCKET,&a,sizeof a-1)==-Q9_ERR_PARAM);
        assert(!control(i,Q9R_SETSTAT,Q9_SS_SOCKET,&a,sizeof a));
    }
    q9_be_put(a.port,2,8000);
    a.flags=Q9_SOCK_PAIRED;
    assert(control(1,Q9R_SETSTAT,Q9_SS_BIND,&a,sizeof a)==-Q9_ERR_PARAM);
    a.flags=0;
    assert(!control(1,Q9R_SETSTAT,Q9_SS_BIND,&a,sizeof a));
    q9_be_put(a.value,4,1);
    assert(!control(1,Q9R_SETSTAT,Q9_SS_LISTEN,&a,sizeof a));
    assert(control(2,Q9R_SETSTAT,Q9_SS_ACCEPT,&a,sizeof a)==-Q9_ERR_BPNUM);
    q9_be_put(a.value,4,7);
    assert(control(2,Q9R_SETSTAT,Q9_SS_ACCEPT,&a,sizeof a)==-Q9_ERR_EAGAIN);
    q9_be_put(a.address,4,server);
    assert(!control(2,Q9R_SETSTAT,Q9_SS_CONNECT,&a,sizeof a));
    assert(!control(2,Q9R_STATUS,Q9_SS_POLL,&a,sizeof a));
    assert(!(a.flags&Q9_SOCK_WRITABLE));
    for(int i=0;i<10;i++) assert(!q9a_driver_dispatch(NULL,Q9D_POLL,0,0));
    assert(!control(2,Q9R_STATUS,Q9_SS_POLL,&a,sizeof a));
    assert(a.flags&Q9_SOCK_WRITABLE);
    char payload[4]={0,1,2,3},out[4];
    assert(control(2,Q9R_READ,0,out,4)==-Q9_ERR_EAGAIN);
    assert(control(2,Q9R_WRITE,0,payload,4)==4);
    for(int i=0;i<10;i++) assert(!q9a_driver_dispatch(NULL,Q9D_POLL,0,0));
    assert(control(2,Q9R_READ,0,out,4)==4 && !memcmp(out,payload,4));
    struct q9a_rfm_job exit_job={.operation=Q9R_CLOSE_MASK,.value=(1U<<1)|(1U<<2)};
    assert(!q9a_driver_dispatch(NULL,Q9D_FILE_JOB,(uintptr_t)&exit_job,sizeof exit_job));
    assert(exit_job.done && !exit_job.result);
    a=(struct q9_socket_info){.version=1,.size=sizeof a,.type=Q9_SOCK_DGRAM};
    assert(!io(1,Q9R_OPEN,NULL));
    assert(!control(1,Q9R_SETSTAT,Q9_SS_SOCKET,&a,sizeof a));
    q9_be_put(a.port,2,8000);
    assert(!control(1,Q9R_SETSTAT,Q9_SS_BIND,&a,sizeof a));
    assert(control(1,Q9R_STATUS,Q9_SS_RECVFROM,&a,sizeof a)==-Q9_ERR_PARAM);
    assert(!io(1,Q9R_CLOSE,NULL));
    puts("PASS native socket connect, poll, binary echo, listener ownership, datagram size and path reuse");
}
static void run_for(uint32_t ms)
{
    for(uint32_t end=tick+ms;(int32_t)(end-tick)>0;tick+=20)
        assert(!q9a_driver_dispatch(NULL,Q9D_POLL,0,0));
}
static int ask_gateway(void)
{
    struct q9_net_job j={.op=Q9_GATEWAY};
    if(io(0,Q9R_WRITE,&j)!=sizeof j) return -1;
    run_for(10000);
    return io(0,Q9R_READ,&j)==sizeof j && j.owner==Q9_PING_DONE?0:-1;
}
static void link_care(void)
{
    assert(!io(0,Q9R_OPEN,NULL));
    /* No radio: the attempts become rarer, but they never stop. */
    run_for(300000);
    assert(reconnects>=8 && reconnects<=20 && !forced);
    steps=5;
    run_for(40000);
    assert(connected && !steps && !ask_gateway());
    puts("PASS native netip returns after a lost link without a command");

    /* The gateway checks stay invisible to a user and to a healthy link. */
    reconnects=0;
    for(unsigned i=0;i<40;i++) { run_for(3700);assert(!ask_gateway()); }
    assert(!reconnects && !forced);

    /* Associated, yet nothing gets through any more. */
    deaf=1;steps=5;
    run_for(200000);
    assert(forced==1 && connected && !steps && !ask_gateway());
    puts("PASS native netip replaces a link whose gateway fell silent");
}
int main(void)
{
    struct q9_local_manager_config config={Q9_LOCAL_MANAGER_ABI,{NULL,radio},NULL,resolve};
    assert(!q9a_driver_dispatch(NULL,Q9D_START,(uintptr_t)&config,sizeof config));
    struct q9_net_job j={0};
    assert(!io(0,Q9R_OPEN,NULL));
    for(int i=0;i<3;i++) {
        j.op=i==2?NET_STATS:Q9_GATEWAY;
        assert(io(0,Q9R_WRITE,&j)==sizeof j);
        if(!i) assert(!size && tick<10); /* DHCP cannot spin inside Write. */
        assert(io(1,Q9R_WRITE,&j)==-Q9_ERR_EVBUSY);
        assert(io(1,Q9R_READ,&j)<0);
        for(int k=0;k<10;k++) assert(!q9a_driver_dispatch(NULL,Q9D_POLL,0,0));
        assert(io(0,Q9R_READ,&j)==sizeof j && j.owner==Q9_PING_DONE);
        if(i<2) assert(j.rtt);
        else assert(q9_be_get(((struct q9_socket_stats *)j.bytes)->tx,4)==6);
    }
    j.op=Q9_GATEWAY;
    assert(io(0,Q9R_WRITE,&j)==sizeof j);
    assert(!io(0,Q9R_CLOSE,NULL));
    for(int k=0;k<10;k++) assert(!q9a_driver_dispatch(NULL,Q9D_POLL,0,0));
    sockets();
    wifi_rights();
    survey_path();
    assert(!io(0,Q9R_OPEN,NULL));
    j=(struct q9_net_job){.op=Q9_ECHO_HOST,.address=server,.length=1};
    assert(io(0,Q9R_WRITE,&j)==sizeof j);
    for(int k=0;k<10;k++) assert(!q9a_driver_dispatch(NULL,Q9D_POLL,0,0));
    assert(io(0,Q9R_READ,&j)==sizeof j && j.owner==Q9_PING_DONE && j.length==1 && j.bytes[0]==64);
    assert(!io(0,Q9R_CLOSE,NULL));
    connected=0;
    assert(io(1,Q9R_WRITE,&j)==-Q9_ERR_NOTRDY);
    puts("PASS native netip DHCP, repeated ping, stats, isolation, abandoned query and link down");
    link_care();
}
