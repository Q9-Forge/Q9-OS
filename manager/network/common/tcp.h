#pragma once
#include <stdint.h>

#define Q9_TCP_MSS 440U
#define Q9_TCP_LAN_MSS 1460U
#define Q9_TCP_BUFFER (4U*Q9_TCP_MSS)
#ifndef Q9_TCP_SLOTS
#define Q9_TCP_SLOTS 4U
#endif
#ifndef Q9_TCP_LINGER
#define Q9_TCP_LINGER 128U
#endif

/* After active close, only the tuple and final ACK are needed for 2MSL. */
struct q9_tcp_linger {
    uint32_t seq,ack,remote,activity;
    uint16_t local_port,remote_port;
    uint8_t peer[6];
};

enum tcp_phase {
    TCP_UNUSED, TCP_RESOLVING, TCP_OPEN, TCP_SYN_RCVD, TCP_ESTABLISHED, TCP_CLOSE_WAIT,
    TCP_FIN_WAIT_1, TCP_FIN_WAIT_2, TCP_CLOSING, TCP_LAST_ACK,
    TCP_TIME_WAIT, TCP_DONE, TCP_FAILED
};
enum tcp_flag { TCP_FIN=1,TCP_SYN=2,TCP_RST=4,TCP_PSH=8,TCP_ACK=16 };
enum q9_stream_result {
    Q9_STREAM_AGAIN=-1, Q9_STREAM_BAD=-2, Q9_STREAM_RESET=-3,
    Q9_STREAM_TIMEOUT=-4, Q9_STREAM_FULL=-5, Q9_STREAM_ROUTE=-6
};

struct q9_tcp_queue {
    uint16_t head,used;
    uint8_t data[Q9_TCP_BUFFER];
};
struct q9_tcp {
    enum tcp_phase phase;
    /* seq is the oldest unacknowledged byte, ack is the next byte expected.
     * flight counts sent bytes (or one SYN or FIN). */
    uint32_t seq,ack,remote,started,activity,handle;
    uint32_t parent,order;
    uint32_t srtt,variance,rto;
    uint16_t cwnd,threshold,credit,recover;
    uint8_t duplicates;
    uint16_t local_port,remote_port,mss,window,flight;
    uint8_t peer[6],retries,shutdown,eof,update,probing,sampling;
    int error;
    struct q9_tcp_queue rx,tx;
    /* Physical ring indices of bytes waiting behind a gap. */
    uint8_t pending[(Q9_TCP_BUFFER+7)/8];
    uint16_t buffered,fin_distance; /* zero or distance to FIN plus one */
};
#define Q9_LISTENERS 2
struct q9_listener { uint32_t id,peer; uint16_t port,backlog; };
struct q9_net_service;
int q9_stream_assign(struct q9_net_service *,struct q9_tcp *);
int q9_stream_bind(struct q9_net_service *,unsigned id,uint32_t addr,unsigned port,uint32_t peer);
int q9_stream_listen(struct q9_net_service *,unsigned id,unsigned backlog);
int q9_stream_pending(struct q9_net_service *,unsigned);
int q9_stream_accept(struct q9_net_service *,unsigned id);
void q9_stream_unbind(struct q9_net_service *,unsigned id);

/* Nonblocking service-owner interface. No borrowed buffers survive a call.
 * Connect returns a positive handle. Status returns 0 while connecting,
 * 1 when usable or a negative error. Read returns 0 for orderly EOF.
 * Shutdown drains queued output then half-closes. Release abandons unread
 * data and invalidates the handle. Drive all connections with q9_net_step. */
int q9_stream_connect(struct q9_net_service *,uint32_t dst,uint16_t port,uint32_t isn);
int q9_stream_status(struct q9_net_service *,int);
int q9_stream_write(struct q9_net_service *,int,const void *,unsigned);
int q9_stream_read(struct q9_net_service *,int,void *,unsigned);
int q9_stream_shutdown(struct q9_net_service *,int);
int q9_stream_release(struct q9_net_service *,int);
