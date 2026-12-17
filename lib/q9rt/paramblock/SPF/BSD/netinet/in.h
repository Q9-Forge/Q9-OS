#pragma once
#include "../sys/socket.h"
#define IPPROTO_TCP 6
#define IPPROTO_UDP 17
#define INADDR_ANY 0U
#define INADDR_BROADCAST UINT32_MAX
#define INADDR_NONE UINT32_MAX
typedef uint32_t in_addr_t;
struct in_addr { union { uint32_t s_addr;uint8_t bytes[4]; }; };
struct sockaddr_in { uint16_t sin_family,sin_port;struct in_addr sin_addr;uint8_t sin_zero[8]; };
static inline uint16_t htons(uint16_t n)
{
    const uint16_t one=1;
    return *(const uint8_t *)&one?(uint16_t)((n<<8)|(n>>8)):n;
}
static inline uint32_t htonl(uint32_t n)
{
    const uint16_t one=1;
    return *(const uint8_t *)&one?((uint32_t)htons(n)<<16)|htons(n>>16):n;
}
#define ntohs htons
#define ntohl htonl
char *inet_ntoa(struct in_addr);
in_addr_t inet_addr(const char *);
