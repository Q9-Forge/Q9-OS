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

/* Fixed tables, on the 64-bit systems only (native/net/bsd_native.c). */
struct servent { char *s_name,**s_aliases;int s_port;char *s_proto; }; /* port in network order */
struct protoent { char *p_name,**p_aliases;int p_proto; };
struct servent *getservbyname(const char *,const char *);
struct protoent *getprotobyname(const char *);

#define Q9_HAVE_NETSTATS 1
struct netstats {
    uint32_t rx,tx,rx_rate,tx_rate,retransmits,drops,recoveries;
    unsigned streams,datagrams,linger;
    uint32_t syn,duplicate_syn,data,fast,fin,duplicate_fin,probes;
    int has_tcp;
};
int getnetstats(struct netstats *);
