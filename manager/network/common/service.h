#pragma once
#include "q9driver.h"
#include "route.h"
#include "tcp.h"
#include "q9sock.h"
#define Q9_DNS_SERVERS 3
#ifndef Q9_DNS_CACHE
#define Q9_DNS_CACHE 8
#endif
struct q9_dns_name { uint8_t size,wire[255]; };
struct q9_dns_record {
    struct q9_dns_name name;
    uint32_t address,started,lifetime;
};
#ifndef Q9_UDP_SLOTS
#define Q9_UDP_SLOTS 4
#endif
#define Q9_UDP_DEPTH 2
#ifndef Q9_ARP_SLOTS
#define Q9_ARP_SLOTS 16
#endif
/* Last known station address. A lookup still asks, but it asks directly. */
struct q9_neighbor { uint32_t address,seen; uint8_t mac[6]; };
struct q9_udp_packet { uint32_t from;uint16_t port,size;uint8_t bytes[Q9_NET_CAP]; };
struct q9_udp_path {
    uint32_t owner;
    uint16_t port,head,count,broadcast_only;
    struct q9_udp_packet queue[Q9_UDP_DEPTH];
};

/* Zero-initialize before first use. One owner per interface. READ returns bytes or zero when idle, WRITE
 * returns zero on success. No caller buffers are retained across steps. */
enum net_phase { DISCOVER, REQUEST, IDLE, RESOLVE, ECHO, DATAGRAM, STREAM, OFFLINE, UDP_SEND };
struct q9_net_service {
    struct q9a_driver_instance dev;
    uint32_t (*millis)(void);
    uint8_t mac[6],peer[6],server_mac[6];
    struct q9_net_interface iface;
    uint32_t xid,server,lease,rtt;
    uint32_t dns[Q9_DNS_SERVERS],dns_generation;
    struct q9_dns_record cache[Q9_DNS_CACHE];
    unsigned cache_next;
    unsigned tx,rx;
    unsigned read_errors,write_errors;
    /* Keep lifetime totals through DHCP and media recovery. */
    struct {
        uint32_t rx,tx,retransmits,drops,recoveries;
        uint32_t syn,duplicate_syn,data,fast,fin,duplicate_fin,probes;
        uint32_t sample,rx_bytes,tx_bytes,rx_rate,tx_rate;
        unsigned had_lease,monitor_link;
    } stats;
    unsigned rx_burst; /* driver receive hint in frames, zero for no limit */
    unsigned mtu; /* zero selects the short-frame radio limit */
    enum net_phase phase;
    uint32_t started,clock,age,renew,rebind,retry;
    unsigned attempts,sequence,renewing;
    unsigned once,hops; /* no echo retry for this request, hop limit of the last answer */
    int result;
    enum net_phase after_arp;
    struct q9_neighbor neighbors[Q9_ARP_SLOTS];
    struct q9_tcp tcp,streams[Q9_TCP_SLOTS],*opening;
    struct q9_tcp_linger linger[Q9_TCP_LINGER];
    struct q9_listener listeners[Q9_LISTENERS];
    uint32_t generation,arrival,linger_sweep;
    struct q9_udp_path udp[Q9_UDP_SLOTS];
    uint32_t target,next_hop;
    uint16_t local_port,remote_port,length;
    uint16_t reply_limit;
    uint8_t data[512]; /* DNS replies stay internal. Public transfers use Q9_NET_CAP. */
};
int q9_udp_bind(struct q9_net_service *,unsigned,uint32_t,unsigned);
int q9_udp_send(struct q9_net_service *,unsigned,uint32_t,unsigned,const void *,unsigned);
int q9_udp_recv(struct q9_net_service *,unsigned,struct q9_udp_packet *);
int q9_udp_poll(struct q9_net_service *,unsigned);
void q9_udp_close(struct q9_net_service *,unsigned);
int q9_udp_sending(const struct q9_net_service *);
int q9_net_begin(struct q9_net_service *,struct q9a_driver_instance,uint32_t (*)(void));
int q9_net_configure(struct q9_net_service *,struct q9a_driver_instance,uint32_t (*)(void));
void q9_net_start(struct q9_net_service *);
void q9_net_step(struct q9_net_service *);
int q9_net_echo(struct q9_net_service *,uint32_t);
int q9_net_ping(struct q9_net_service *);
/* Idempotent request, up to three sends. Read data/length on result==0. */
int q9_net_udp_query(struct q9_net_service *,uint32_t,uint16_t,const void *,unsigned);
int q9_net_tcp_query(struct q9_net_service *,uint32_t,uint16_t,uint32_t,const void *,unsigned);
void q9_tcp_disconnect(struct q9_net_service *);
void q9_tcp_resolved(struct q9_net_service *,int);
int q9_tcp_poll(struct q9_net_service *,uint32_t);
int q9_tcp_input(struct q9_net_service *,const uint8_t *,unsigned);
