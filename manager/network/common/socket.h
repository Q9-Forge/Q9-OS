#pragma once
#include "q9sock.h"
#include "module.h"

/* Trusted manager to service operations. No user pointers in a job. */
enum { NET_BIND=100, NET_LISTEN, NET_ACCEPT, NET_UNBIND, NET_IFINFO, NET_ENDPOINT };
#define Q9_NET_PATH_ABI 3U
