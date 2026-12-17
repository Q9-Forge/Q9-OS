/* Internal service state. No device registers or native socket structures. */
#ifndef Q9_NET_ROUTE_H
#define Q9_NET_ROUTE_H
#include <stdint.h>

struct q9_net_interface {
    uint32_t id;          /* Nonzero service ID, unique for this attachment. */
    uint32_t address;     /* IPv4 numeric value, e.g. 192.0.2.1 = 0xc0000201. */
    uint32_t gateway;     /* Zero for a connected subnet only. */
    uint16_t metric;
    uint8_t prefix;       /* Connected prefix length, 1..32. */
    uint8_t link_up;      /* Driver reports a usable data link. */
};

struct q9_net_route {
    uint32_t interface_id;
    uint32_t next_hop;
};

/* Resolve a unicast destination against a stable snapshot. Zero binding
 * selects automatically. Returns a positive Q9 error or Q9_ERR_OK. */
int q9_net_route4(const struct q9_net_interface *interfaces, uint32_t count,
                  uint32_t destination, uint32_t binding, struct q9_net_route *out);
#endif
