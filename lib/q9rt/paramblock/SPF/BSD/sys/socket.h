#pragma once
#include "types.h"
#define AF_INET 2
#define SOCK_DGRAM 2
struct sockaddr { uint16_t sa_family;uint8_t data[14]; };
int socket(int,int,int);
