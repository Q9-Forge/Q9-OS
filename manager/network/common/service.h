#pragma once
#include "q9driver.h"
#include "route.h"
#include "tcp.h"

/* Zero-initialize before first use. One owner per interface. READ returns bytes or zero when idle, WRITE
 * returns zero on success. No caller buffers are retained across steps. */
enum net_phase { DISCOVER, REQUEST, IDLE, RESOLVE, ECHO, DATAGRAM, STREAM, OFFLINE };
struct q9_net_service {
    struct q9a_driver_instance dev;
    uint32_t (*millis)(void);
    uint8_t mac[6],peer[6],server_mac[6];
    struct q9_net_interface iface;
    uint32_t xid,server,dns,lease,rtt;
    unsigned tx,rx;
    unsigned read_errors,write_errors;
    unsigned mtu; /* zero selects the short-frame radio limit */
    enum net_phase phase;
    uint32_t started,clock,age,renew,rebind,retry;
    unsigned attempts,sequence,renewing;
    int result;
    enum net_phase after_arp;
    struct q9_tcp tcp,streams[Q9_TCP_SLOTS],*opening;
    struct q9_tcp_linger linger[Q9_TCP_LINGER];
    struct q9_listener listeners[Q9_LISTENERS];
    uint32_t generation,arrival;
    uint32_t target,next_hop;
    uint16_t local_port,remote_port,length;
    uint8_t data[452]; /* short-frame driver limit minus Ethernet, IPv4 and UDP */
};
void q9_net_start(struct q9_net_service *);
void q9_net_step(struct q9_net_service *);
int q9_net_ping(struct q9_net_service *);
/* Idempotent request, up to three sends. Read data/length on result==0. */
int q9_net_udp_query(struct q9_net_service *,uint32_t,uint16_t,const void *,unsigned);
int q9_net_tcp_query(struct q9_net_service *,uint32_t,uint16_t,uint32_t,const void *,unsigned);
void q9_tcp_disconnect(struct q9_net_service *);
void q9_tcp_resolved(struct q9_net_service *,int);
int q9_tcp_poll(struct q9_net_service *,uint32_t);
int q9_tcp_input(struct q9_net_service *,const uint8_t *,unsigned);
