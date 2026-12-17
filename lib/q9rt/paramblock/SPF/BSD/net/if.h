#pragma once
#include "../sys/socket.h"
#define IFNAMSIZ 16
struct ifreq {
    char ifr_name[IFNAMSIZ];
    union { struct sockaddr ifr_addr;uint16_t ifr_flags;uint32_t ifr_mtu; };
};
