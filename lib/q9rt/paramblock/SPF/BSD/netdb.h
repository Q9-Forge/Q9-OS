#pragma once
#include "netinet/in.h"
struct rtreq { struct sockaddr dst,gateway,netmask;unsigned flags; };
struct rtreq *getroutent(void);
void endroutent(void);

struct hostent {
    char *h_name,**h_aliases;
    int h_addrtype,h_length;
    char **h_addr_list;
};
#define h_addr h_addr_list[0]
struct hostent *gethostbyname(const char *);

#define Q9_HAVE_NETSTATS 1
struct netstats {
    uint32_t rx,tx,rx_rate,tx_rate,retransmits,drops,recoveries;
    unsigned streams,datagrams,linger;
    uint32_t syn,duplicate_syn,data,fast,fin,duplicate_fin,probes;
    int has_tcp;
};
int getnetstats(struct netstats *);
