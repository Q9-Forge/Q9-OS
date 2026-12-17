#pragma once
#include "netinet/in.h"
struct rtreq { struct sockaddr dst,gateway,netmask;unsigned flags; };
struct rtreq *getroutent(void);
void endroutent(void);
