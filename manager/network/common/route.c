#include "route.h"
#include "q9errno.h"

int q9_net_route4(const struct q9_net_interface *interfaces, uint32_t count,
                  uint32_t destination, uint32_t binding, struct q9_net_route *out)
{
    if (!out) return Q9_ERR_PARAM;
    out->interface_id = out->next_hop = 0;
    if ((!interfaces && count) || !destination || (destination >> 28) >= 14)
        return Q9_ERR_PARAM;

    const struct q9_net_interface *best = 0;
    uint8_t longest = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const struct q9_net_interface *link = &interfaces[i];
        if (!link->id || !link->link_up || !link->address ||
            !link->prefix || link->prefix > 32 ||
            (binding && link->id != binding)) continue;

        uint32_t mask = UINT32_MAX << (32 - link->prefix);
        uint32_t subnet = link->address & mask;
        uint8_t prefix = (destination & mask) == subnet ? link->prefix : 0;
        if (!prefix && (!link->gateway || link->gateway == link->address ||
                        (link->gateway & mask) != subnet)) continue;

        /* A connected route wins over any default. Stable IDs break ties
         * independently of driver enumeration order or link technology. */
        if (prefix < longest) continue;
        if (best && prefix == longest) {
            if (link->metric > best->metric) continue;
            if (link->metric == best->metric && link->id > best->id) continue;
        }
        best = link;
        longest = prefix;
    }
    if (!best) return Q9_ERR_NOTRDY;
    out->interface_id = best->id;
    out->next_hop = longest ? destination : best->gateway;
    return Q9_ERR_OK;
}
