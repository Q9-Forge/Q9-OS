/* Synthetic station test only. Two signed clients, with a deliberately
 * invalid first connection. No external interface or real credentials. */
#include "../../../manager/network/common/terminal_record.h"
static const uint8_t lab_key[32]={1};
static unsigned connection,attempts,record,closed;
static uint32_t next_seq;
void test_terminal_start(void) { connection=1; }
static void terminal_frame(unsigned flags,uint32_t seq,uint32_t ack,int open)
{
    unsigned slot=connection==3;
    uint8_t *p=pending+34,*payload=p+20;
    unsigned n=0;
    memset(pending,0,sizeof pending);
    if(open) {
        n=term_seal(lab_key,payload,slot,TERM_OPEN,0,0);
        if(connection==1) payload[n-1]^=1;
        char command[]="echo LAB0\rexit\r";
        command[8]+=slot;
        memcpy(payload+n+TERM_HEADER,command,sizeof command-1);
        n+=term_seal(lab_key,payload+n,slot,TERM_DATA,1,sizeof command-1);
    }
    next_seq=seq+n+!!(flags&TCP_SYN)+!!(flags&TCP_FIN);
    ethernet(pending,(uint8_t[]){2,0,0,0,0,1},peer,0x800);
    ip_header(pending+14,40+n,6,server,addr);
    wr16(p,51000+connection);wr16(p+2,19010);
    wr32(p+4,seq);wr32(p+8,ack);p[12]=0x50;p[13]=flags;wr16(p+14,4096);
    wr16(p+16,transport_sum(pending+14,p,20+n));
    size=54+n;
}
static int terminal_client(const uint8_t *f,unsigned n)
{
    const uint8_t *p=f+34;
    unsigned len=rd16(f+16)-20;
    PEER_CHECK(!size && ipv4(f,n,6)==20 && len>=20 && !transport_sum(f+14,p,len));
    PEER_CHECK(rd16(p+2)==51000+connection);
    extern void Q9X_KPrintf(const char *,...);
    if(p[13]&TCP_SYN) {
        attempts=record=closed=0;
        terminal_frame(TCP_ACK,301,rd32(p+4)+1,1);
    } else if(p[13]&TCP_RST) {
        PEER_CHECK(connection==1 && !record);
        Q9X_KPrintf("Rejected invalid terminal authenticator\n");
        connection++;attempts=next_seq=0;
    } else if(p[13]&TCP_FIN) {
        PEER_CHECK(closed && record>=3);
        terminal_frame(TCP_ACK|TCP_FIN,next_seq,rd32(p+4)+1,0);
    } else if(len>20) {
        PEER_CHECK(connection>1 && term_valid(lab_key,p+20,len-20,128+(connection==3),record));
        if(!record) PEER_CHECK(p[21]==TERM_OPEN);
        if(p[21]==TERM_CLOSE) closed=1;
        if(p[21]==TERM_DATA) {
            for(unsigned i=28;i+6<len-32;i++)
                if(!memcmp(p+i,"\nLAB",4) && p[i+4]=='0'+(connection==3) && p[i+5]=='\r')
                    Q9X_KPrintf("Verified remote shell %u\n",connection-2);
        }
        record++;
        terminal_frame(TCP_ACK,next_seq,rd32(p+4)+len-20,0);
    } else if(closed && rd32(p+8)==next_seq) {
        connection++;attempts=next_seq=0;
    }
    return 0;
}
