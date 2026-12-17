#pragma once
#include "../sys/socket.h"
struct in_addr { uint8_t bytes[4]; };
struct sockaddr_in { uint16_t sin_family,sin_port;struct in_addr sin_addr;uint8_t pad[8]; };
char *inet_ntoa(struct in_addr);
