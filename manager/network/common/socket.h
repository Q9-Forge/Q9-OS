#pragma once
#include "q9sock.h"
#include "module.h"

/* Trusted manager to service operations. No user pointers in a job. */
enum { NET_BIND=100, NET_LISTEN, NET_ACCEPT, NET_UNBIND, NET_IFINFO, NET_ENDPOINT, NET_POLL,
       NET_UDP_BIND,NET_UDP_SEND,NET_UDP_RECV,NET_UDP_POLL,NET_CHECK_PACKET,NET_STATS,NET_TCP_STATS };
#define Q9_NET_PATH_ABI 3U
