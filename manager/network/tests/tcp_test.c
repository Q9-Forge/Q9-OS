#include <assert.h>
#include <stdio.h>
#include "../common/service.c"

static uint32_t now;
static uint32_t ms(void) {return now;}
static const uint32_t addr=0xc0000202,server=0xc0000203;
static const uint8_t peer[6]={2,0,0,0,0,3};
static uint8_t tx[1514],rx[512];
static unsigned count,rxlen;
static int64_t driver(void *ctx,uint64_t op,uintptr_t a,uintptr_t n)
{
    (void)ctx;
    if(op==Q9D_READ) {
        unsigned len=rxlen;
        assert(len<=n);
        memcpy((void *)a,rx,len);
        rxlen=0;
        return len;
    }
    assert(op==Q9D_WRITE && n<=sizeof tx);
    count++;
    memcpy(tx,(const void *)a,n);
    if(rd16(tx+12)==0x806) {
        assert(rd32(tx+38)==server);
        ethernet(rx,tx+6,peer,0x806);
        memcpy(rx+14,tx+14,6);
        wr16(rx+20,2);memcpy(rx+22,peer,6);wr32(rx+28,server);
        memcpy(rx+32,tx+6,6);wr32(rx+38,addr);
        rxlen=60;
    } else {
        assert(ipv4(tx,n,6)==20 && !memcmp(tx,peer,6));
        assert(rd16(tx+36)==9000 && rd32(tx+30)==server);
        assert(!transport_sum(tx+14,tx+34,rd16(tx+16)-20));
    }
    return 0;
}
static struct q9_net_service s={.dev.entry=driver,.mac={2,0,0,0,0,1},.millis=ms};
static void reply(uint32_t seq,uint32_t ack,unsigned flags,const char *msg)
{
    unsigned len=strlen(msg);
    memset(rx,0,sizeof rx);
    ethernet(rx,s.mac,peer,0x800);
    ip_header(rx+14,40+len,6,server,addr);
    uint8_t *p=rx+34;
    wr16(p,9000);wr16(p+2,s.local_port);wr32(p+4,seq);wr32(p+8,ack);
    p[12]=0x50;p[13]=flags;wr16(p+14,1024);
    memcpy(p+20,msg,len);
    wr16(p+16,transport_sum(rx+14,p,len+20));
    rxlen=54+len;
}
static void start(void)
{
    assert(!q9_net_tcp_query(&s,server,9000,UINT32_MAX-1,"test",4));
    q9_net_step(&s);
    assert(s.phase==STREAM);
    q9_net_step(&s);
    assert(tx[47]==TCP_SYN && rd32(tx+38)==UINT32_MAX-1);
    assert(rd16(tx+56)==440);
}
static void segment(uint32_t seq,uint32_t ack,unsigned flags,unsigned window,const char *msg)
{
    reply(seq,ack,flags,msg);
    uint8_t *p=rx+34;
    if(flags&TCP_SYN) {
        p[12]=0x60;p[20]=2;p[21]=4;wr16(p+22,5);
        wr16(rx+24,0);ip_header(rx+14,44,6,server,addr);
        rxlen+=4;
    }
    wr16(p+14,window);
    wr16(p+16,0);
    wr16(p+16,transport_sum(rx+14,p,rxlen-34));
    q9_net_step(&s);
}
static int connect_stream(void)
{
    int h=q9_stream_connect(&s,server,9000,100);
    assert(h>0 && !q9_stream_status(&s,h));
    q9_net_step(&s);q9_net_step(&s);
    assert(tx[47]==TCP_SYN);
    s.local_port=rd16(tx+34);
    segment(UINT32_MAX-2,101,TCP_SYN|TCP_ACK,3,"");
    assert(q9_stream_status(&s,h)==1);
    return h;
}
static void burst_limit(void)
{
    s.mtu=480;s.rx_burst=1;
    int h=connect_stream();
    assert(rd16(tx+48)==440);
    char msg[441],out[440];
    memset(msg,'a',440);msg[440]=0;
    uint32_t seq=s.streams[0].ack;
    segment(seq,101,TCP_ACK,20,msg);
    unsigned prior=count;
    assert(q9_stream_read(&s,h,out,440)==440);
    q9_net_step(&s);
    assert(count==prior);
    for(unsigned i=1;i<=4;i++) {
        segment(seq+i*440,101,TCP_ACK,20,msg);
        assert(rd16(tx+48)==(i==4?0:440));
    }
    assert(q9_stream_read(&s,h,out,440)==440);
    q9_net_step(&s);
    assert(rd16(tx+48)==440);
    assert(!q9_stream_release(&s,h));
    s.mtu=s.rx_burst=0;
    puts("PASS bounded receive bursts, redundant ACK suppression and zero-window reopen");
}
static void reorder(void)
{
    int h=connect_stream();
    char buf[Q9_TCP_BUFFER];
    struct q9_tcp *t=&s.streams[0];
    uint32_t base=t->ack;
    t->rx.head=Q9_TCP_BUFFER-5;
    segment(base+7,101,TCP_ACK|TCP_FIN,20,"hij");
    segment(base+4,100,TCP_ACK,0,"ef");
    segment(base+4,101,TCP_ACK,20,"XX");
    segment(base+Q9_TCP_BUFFER,101,TCP_ACK,20,"X");
    assert(t->buffered==5 && rd32(tx+42)==base);
    assert(q9_stream_read(&s,h,buf,sizeof buf)==Q9_STREAM_AGAIN);
    segment(base,100,TCP_ACK,0,"ab");
    assert(t->window==3);
    assert(q9_stream_read(&s,h,buf,2)==2 && !memcmp(buf,"ab",2));
    segment(base+2,101,TCP_ACK,20,"cdX");
    assert(t->ack==base+6 && t->buffered==3 && !t->eof);
    segment(base+6,101,TCP_ACK,20,"g");
    assert(rd32(tx+42)==base+11 && !t->buffered && t->eof);
    assert(q9_stream_read(&s,h,buf,sizeof buf)==8 && !memcmp(buf,"cdefghij",8));
    assert(!q9_stream_read(&s,h,buf,sizeof buf));
    assert(!q9_stream_release(&s,h));
    puts("PASS TCP gap recovery, duplicate overlap, wrapped ring and deferred FIN");
}
static void reordered_download(void)
{
    int h=connect_stream();
    char data[4][441],buf[439];
    uint32_t base=s.streams[0].ack;
    for(unsigned block=0;block<64;block++) {
        for(unsigned part=0;part<4;part++) {
            for(unsigned j=0;j<440;j++) data[part][j]='A'+(block+part+j)%26;
            data[part][440]=0;
        }
        for(unsigned part=3;part;part--) {
            segment(base+part*440,101,TCP_ACK,20,data[part]);
            assert(rd32(tx+42)==base);
            assert(q9_stream_read(&s,h,buf,sizeof buf)==Q9_STREAM_AGAIN);
        }
        segment(base,101,TCP_ACK,20,data[0]);
        base+=1760;
        assert(rd32(tx+42)==base && !rd16(tx+48));
        for(unsigned i=0;i<1760;) {
            int n=q9_stream_read(&s,h,buf,sizeof buf);
            assert(n>0);
            for(int j=0;j<n;j++,i++) assert(buf[j]==data[i/440][i%440]);
        }
    }
    assert(!q9_stream_release(&s,h));
    puts("PASS 112640 bytes in reversed receive windows without retransmission");
}
static void sliding(void)
{
    int h=connect_stream();
    struct q9_tcp *t=&s.streams[0];
    char data[40]="abcdefghijklmnopqrstuvwxyz";
    segment(UINT32_MAX-1,101,TCP_ACK,40,"");
    assert(q9_stream_write(&s,h,data,35)==35);
    segment(UINT32_MAX-1,101,TCP_ACK,40,"");
    q9_net_step(&s);
    assert(t->flight==10 && rd32(tx+38)==106 && !memcmp(tx+54,"fghij",5));
    segment(UINT32_MAX-1,111,TCP_ACK,40,"");
    q9_net_step(&s);q9_net_step(&s);
    assert(t->cwnd==15 && t->flight==15);
    for(unsigned i=0;i<3;i++) segment(UINT32_MAX-1,111,TCP_ACK,40,"");
    assert(t->recover==15 && rd32(tx+38)==111 && !memcmp(tx+54,"klmno",5));
    segment(UINT32_MAX-1,116,TCP_ACK,40,"");
    assert(t->recover==10 && rd32(tx+38)==116 && !memcmp(tx+54,"pqrst",5));
    segment(UINT32_MAX-1,126,TCP_ACK,40,"");
    assert(!t->recover && t->cwnd==10);
    q9_net_step(&s);now+=t->rto;q9_net_step(&s);
    assert(t->flight==10 && t->cwnd==5 && rd32(tx+38)==126);
    segment(UINT32_MAX-1,136,TCP_ACK,40,"");
    assert(!t->flight && !t->tx.used);
    assert(!q9_stream_release(&s,h));
    puts("PASS sliding send window, growth, fast retransmit, partial recovery and timeout");
}
static void streams(void)
{
    int h=connect_stream();
    char buffer[Q9_TCP_BUFFER+1]={0};
    assert(q9_stream_read(&s,h,buffer,1)==Q9_STREAM_AGAIN);
    assert(q9_stream_write(&s,h,"abcdefgh",8)==8);
    q9_net_step(&s);
    assert(rd16(tx+16)==43 && !memcmp(tx+54,"abc",3));
    segment(UINT32_MAX-1,102,TCP_ACK,2,"");
    now+=1000;q9_net_step(&s);
    assert(rd32(tx+38)==102 && rd16(tx+16)==42 && !memcmp(tx+54,"bc",2));
    segment(UINT32_MAX-1,104,TCP_ACK,0,"");
    now+=1000;q9_net_step(&s);
    assert(rd16(tx+16)==41 && tx[54]=='d');
    segment(UINT32_MAX-1,104,TCP_ACK,10,"abc");
    assert(rd32(tx+42)==1 && tx[54]=='d');
    q9_net_step(&s);
    assert(rd32(tx+38)==105 && rd16(tx+16)==44 && !memcmp(tx+54,"efgh",4));
    segment(0,105,TCP_ACK,10,"cdef");
    assert(rd32(tx+42)==4 && rd32(tx+38)==109 && rd16(tx+16)==40);
    segment(0,105,TCP_ACK,10,"cdef");
    assert(q9_stream_read(&s,h,buffer,sizeof buffer)==6 && !memcmp(buffer,"abcdef",6));
    segment(4,109,TCP_ACK,10,"");
    segment(7,109,TCP_RST,10,"");
    assert(q9_stream_status(&s,h)==1);
    memset(buffer,'x',440);buffer[440]=0;
    for(unsigned i=0;i<4;i++) segment(4+i*440,109,TCP_ACK,10,buffer);
    assert(!rd16(tx+48));
    segment(4+Q9_TCP_BUFFER,109,TCP_ACK,10,"z");
    assert(rd32(tx+42)==4+Q9_TCP_BUFFER);
    assert(q9_stream_read(&s,h,buffer,37)==37);
    q9_net_step(&s);assert(rd16(tx+48)==37);
    segment(4+Q9_TCP_BUFFER,109,TCP_ACK,10,"z");
    assert(q9_stream_read(&s,h,buffer,sizeof buffer)==Q9_TCP_BUFFER-36);
    assert(buffer[Q9_TCP_BUFFER-37]=='z');
    assert(!q9_stream_shutdown(&s,h) && !q9_stream_shutdown(&s,h));
    assert(q9_stream_write(&s,h,"1",1)==Q9_STREAM_BAD);
    q9_net_step(&s);assert(tx[47]==(TCP_FIN|TCP_ACK));
    segment(5+Q9_TCP_BUFFER,110,TCP_ACK|TCP_FIN,10,"ok");
    assert(q9_stream_read(&s,h,buffer,4)==2 && !memcmp(buffer,"ok",2));
    assert(!q9_stream_read(&s,h,buffer,1));
    assert(!q9_stream_release(&s,h) && q9_stream_status(&s,h)==Q9_STREAM_BAD);
    assert(s.linger[0].local_port==s.local_port);
    unsigned prior=count;
    segment(5+Q9_TCP_BUFFER,110,TCP_ACK|TCP_FIN,10,"ok");
    assert(count==prior+1 && tx[47]==TCP_ACK && rd32(tx+42)==8+Q9_TCP_BUFFER);
    int ids[Q9_TCP_SLOTS];
    for(unsigned i=0;i<Q9_TCP_SLOTS;i++) ids[i]=connect_stream();
    assert(q9_stream_connect(&s,server,9000,1)==Q9_STREAM_FULL);
    assert(q9_stream_status(&s,h)==Q9_STREAM_BAD);
    h=ids[0];
    assert(q9_stream_write(&s,h,buffer,sizeof buffer)==Q9_TCP_BUFFER);
    assert(q9_stream_write(&s,h,buffer,1)==Q9_STREAM_AGAIN);
    q9_net_step(&s);assert(rd16(tx+16)==43);
    s.local_port=rd16(tx+34);
    segment(UINT32_MAX-1,104,TCP_ACK,100,"");
    assert(rd16(tx+16)==45); /* negotiated MSS */
    segment(UINT32_MAX-1,104,TCP_RST,100,"");
    assert(q9_stream_status(&s,h)==Q9_STREAM_RESET);
    for(unsigned i=0;i<Q9_TCP_SLOTS;i++) {
        if(i) assert(q9_stream_status(&s,ids[i])==1);
        assert(!q9_stream_release(&s,ids[i]));
    }
    now+=120000;q9_net_step(&s);
    assert(!s.linger[0].local_port);
    h=q9_stream_connect(&s,server,9000,1);
    assert(h>0 && !q9_stream_release(&s,h) && s.phase==IDLE && !s.opening);
    h=connect_stream();
    assert(q9_stream_write(&s,h,"123",3)==3);
    q9_net_step(&s);
    now+=950;
    segment(UINT32_MAX-1,104,TCP_ACK,10,"");
    assert(s.streams[0].rto>=1000);
    assert(!q9_stream_release(&s,h));
    h=q9_stream_connect(&s,server,9000,500);
    assert(h>0);
    q9_net_step(&s);q9_net_step(&s);s.local_port=rd16(tx+34);
    now+=800;
    segment(31,501,TCP_SYN|TCP_ACK,5,"");
    assert(s.streams[0].rto==2400);
    assert(q9_stream_write(&s,h,"hi",2)==2);
    q9_net_step(&s);prior=count;
    now+=2399;q9_net_step(&s);assert(count==prior);
    now++;q9_net_step(&s);assert(count==prior+1);
    segment(32,503,TCP_ACK,5,"");
    assert(s.streams[0].rto==2400); /* ambiguous ACK after retransmit */
    assert(!q9_stream_release(&s,h));
    start();
    segment(30,UINT32_MAX,TCP_SYN|TCP_ACK,0,"");
    now+=1000;q9_net_step(&s);
    now+=6000;q9_net_step(&s);
    assert(s.phase==IDLE && s.result==-4);
    puts("PASS persistent streams, window probes, partial ACK, MSS, overlap, backpressure and handle reuse");
}
static void boundaries(void)
{
    /* The legacy request and a persistent connection share the same
     * peer and destination port. Only the local ports distinguish them. */
    int h=connect_stream();
    uint16_t stream_port=s.local_port;
    char data[Q9_TCP_MSS+2];
    memset(data,'q',Q9_TCP_MSS);
    data[Q9_TCP_MSS]=0;
    start();
    uint16_t query_port=s.local_port;
    assert(query_port!=stream_port);
    segment(30,UINT32_MAX,TCP_SYN|TCP_ACK,4096,"");
    s.local_port=stream_port;
    segment(UINT32_MAX-1,101,TCP_ACK,4096,"hello");
    assert(s.phase==STREAM && !s.length);
    s.local_port=query_port;
    segment(31,3,TCP_ACK,4096,data);
    assert(s.length==Q9_TCP_MSS && rd16(tx+48)==1);
    segment(31+Q9_TCP_MSS,3,TCP_ACK|TCP_FIN,4096,"");
    assert(tx[47]==(TCP_ACK|TCP_FIN));
    segment(32+Q9_TCP_MSS,4,TCP_ACK,4096,"");
    assert(s.phase==IDLE && !s.result && !memcmp(s.data,data,Q9_TCP_MSS));
    start();
    segment(30,UINT32_MAX,TCP_SYN|TCP_ACK,4096,"");
    data[Q9_TCP_MSS]='x';data[Q9_TCP_MSS+1]=0;
    segment(31,3,TCP_ACK,4096,data);
    assert(s.phase==IDLE && s.result<0 && !s.length);
    assert(q9_stream_read(&s,h,data,sizeof data)==5 && !memcmp(data,"hello",5));
    s.local_port=stream_port;
    assert(!q9_stream_shutdown(&s,h));
    q9_net_step(&s);
    segment(3,101,TCP_ACK|TCP_FIN,4096,"");
    assert(s.streams[0].phase==TCP_CLOSING && !q9_stream_read(&s,h,data,1));
    segment(4,102,TCP_ACK,4096,"");
    assert(s.streams[0].phase==TCP_TIME_WAIT && !q9_stream_release(&s,h));
    puts("PASS interleaved query and stream, exact and over-limit replies, simultaneous close");
}
static void passive(void)
{
    unsigned before=count;
    s.local_port=19009;
    assert(q9_stream_bind(&s,7,server,19009,0)==Q9_STREAM_BAD);
    assert(q9_stream_bind(&s,7,0,49152,0)==Q9_STREAM_BAD);
    assert(!q9_stream_bind(&s,7,addr,19009,server+1));
    assert(q9_stream_bind(&s,8,0,19009,0)==Q9_STREAM_FULL);
    assert(!q9_stream_listen(&s,7,1));
    segment(7,0,TCP_SYN,100,"");
    assert(count==before); /* paired source filter */
    q9_stream_unbind(&s,7);
    assert(!q9_stream_bind(&s,7,0,19009,server));
    segment(7,0,TCP_SYN,100,"");
    assert(count==before); /* bound but not listening */
    assert(q9_stream_listen(&s,7,Q9_TCP_SLOTS+1)==Q9_STREAM_BAD);
    assert(!q9_stream_listen(&s,7,1));
    segment(UINT32_MAX,0,TCP_SYN,100,"");
    assert(count==before+1 && tx[47]==(TCP_SYN|TCP_ACK) && !rd32(tx+42));
    uint32_t isn=rd32(tx+38);
    segment(UINT32_MAX,0,TCP_SYN,100,"");
    assert(count==before+2 && rd32(tx+38)==isn);
    now+=1000;q9_net_step(&s);
    assert(count==before+3 && rd32(tx+38)==isn);
    segment(0,isn+2,TCP_ACK,100,"wrong");
    assert(q9_stream_accept(&s,7)==Q9_STREAM_AGAIN);
    segment(0,isn+1,TCP_ACK,100,"first");
    int h=q9_stream_accept(&s,7);
    assert(h>0 && q9_stream_accept(&s,7)==Q9_STREAM_AGAIN);
    q9_stream_unbind(&s,7);
    char data[8]={0};
    assert(q9_stream_read(&s,h,data,sizeof data)==5 && !strcmp(data,"first"));
    assert(!q9_stream_release(&s,h));
    assert(!q9_stream_bind(&s,8,0,19009,0) && !q9_stream_listen(&s,8,1));
    segment(8,0,TCP_SYN,100,"");
    for(unsigned delay=1000;delay<=4000;delay*=2) { now+=delay;q9_net_step(&s); }
    before=count;
    segment(10,0,TCP_SYN,100,"");
    assert(count==before+1);
    segment(11,rd32(tx+38)+1,TCP_ACK,100,"");
    now+=30000;q9_net_step(&s);
    assert(q9_stream_accept(&s,8)==Q9_STREAM_AGAIN);
    q9_stream_unbind(&s,8);
    puts("PASS passive TCP, source filter, duplicate SYN, invalid ACK, timeout and listener lifetime");
}
static void repeated_close(void)
{
    q9_tcp_disconnect(&s);
    for(unsigned i=0;i<Q9_TCP_LINGER;i++) {
        int h=connect_stream();
        assert(!q9_stream_shutdown(&s,h));
        q9_net_step(&s);
        segment(UINT32_MAX-1,102,TCP_ACK|TCP_FIN,40,"");
        assert(!q9_stream_release(&s,h));
        assert(s.linger[i].local_port==s.local_port);
        for(unsigned j=0;j<i;j++) assert(s.linger[j].local_port!=s.local_port);
    }
    int h=connect_stream();
    assert(!q9_stream_shutdown(&s,h));
    q9_net_step(&s);
    segment(UINT32_MAX-1,102,TCP_ACK|TCP_FIN,40,"");
    assert(!q9_stream_release(&s,h) && s.streams[0].phase==TCP_TIME_WAIT);
    now+=119999;q9_net_step(&s);
    assert(s.linger[0].local_port);
    now+=1000;q9_net_step(&s);
    for(unsigned i=0;i<Q9_TCP_LINGER;i++) assert(!s.linger[i].local_port);
    h=connect_stream();
    assert(!q9_stream_release(&s,h));
    puts("PASS TIME_WAIT capacity, safe overflow, expiry and reuse");
}
int main(void)
{
    now=UINT32_MAX-100;
    q9_net_start(&s);
    s.phase=IDLE;s.lease=UINT32_MAX;
    s.iface.address=addr;s.iface.prefix=24;
    assert(q9_net_tcp_query(&s,server,9000,1,"",0)<0);
    start();
    unsigned first=count;
    now+=999;q9_net_step(&s);assert(first==count);
    now++;q9_net_step(&s);assert(count==first+1 && tx[47]==TCP_SYN);
    assert(s.stats.retransmits==1 && s.stats.syn==1);
    reply(30,0,TCP_SYN|TCP_ACK,"");q9_net_step(&s);
    assert(s.tcp.phase==TCP_OPEN);
    reply(30,UINT32_MAX,TCP_SYN|TCP_ACK,"");rx[50]^=1;q9_net_step(&s);
    assert(s.stats.drops==1);
    assert(s.tcp.phase==TCP_OPEN);
    reply(30,UINT32_MAX,TCP_SYN|TCP_ACK,"");q9_net_step(&s);
    assert(s.tcp.phase==TCP_ESTABLISHED && s.tcp.flight==4 && tx[47]==(TCP_PSH|TCP_ACK));
    assert(rd32(tx+42)==31 && !memcmp(tx+54,"test",4));
    now+=1000;q9_net_step(&s);
    assert(rd32(tx+38)==UINT32_MAX && !memcmp(tx+54,"test",4));
    reply(31,3,TCP_ACK,"");q9_net_step(&s);
    assert(s.tcp.phase==TCP_ESTABLISHED && !s.tcp.flight);
    reply(34,3,TCP_ACK,"bad");q9_net_step(&s);
    assert(rd32(tx+42)==31 && !s.length);
    for(unsigned i=0;i<2;i++) {
        reply(31,3,TCP_ACK,"one");q9_net_step(&s);
        assert(s.length==3 && rd32(tx+42)==34);
    }
    reply(34,3,TCP_FIN|TCP_ACK,"two");q9_net_step(&s);
    assert(tx[47]==(TCP_FIN|TCP_ACK) && rd32(tx+42)==38);
    now+=1000;q9_net_step(&s);
    assert(tx[47]==(TCP_FIN|TCP_ACK));
    reply(38,4,TCP_ACK,"");q9_net_step(&s);
    assert(s.phase==IDLE && !s.result && s.length==6 && !memcmp(s.data,"onetwo",6));
    start();
    reply(0,UINT32_MAX,TCP_RST|TCP_ACK,"");q9_net_step(&s);
    assert(s.phase==IDLE && s.result==-6);
    start();
    for(unsigned delay=1000;delay<=4000;delay*=2) { now+=delay;q9_net_step(&s); }
    assert(s.phase==IDLE && s.result==-4 && s.lease);
    burst_limit();
    reorder();
    reordered_download();
    sliding();
    streams();
    boundaries();
    passive();
    assert(s.stats.syn && s.stats.fin && s.stats.data && s.stats.fast && s.stats.duplicate_syn);
    assert(s.stats.retransmits==s.stats.syn+s.stats.fin+s.stats.data+s.stats.fast+
           s.stats.duplicate_syn+s.stats.duplicate_fin);
    repeated_close();
    int ids[Q9_TCP_SLOTS];
    for(unsigned i=0;i<Q9_TCP_SLOTS;i++) ids[i]=connect_stream();
    int last=ids[Q9_TCP_SLOTS-1];
    assert(!q9_stream_shutdown(&s,last));
    assert(!q9_stream_release(&s,last));
    assert(q9_stream_connect(&s,server,9000,1)==Q9_STREAM_AGAIN);
    q9_net_step(&s);
    segment(UINT32_MAX-1,102,TCP_ACK|TCP_FIN,40,"");
    q9_net_step(&s);
    last=connect_stream();
    assert(!q9_stream_shutdown(&s,last) && !q9_stream_release(&s,last));
    q9_net_step(&s);
    now+=3001;
    assert(q9_stream_connect(&s,server,9000,1)==Q9_STREAM_AGAIN);
    now+=5000;
    assert(q9_stream_connect(&s,server,9000,1)==Q9_STREAM_FULL);
    puts("PASS retry during last close, reuse after FIN and bounded wait");
    puts("PASS TCP handshake, retransmit, sequence wrap, reordering, duplicate, FIN, reset and timeout");
}
