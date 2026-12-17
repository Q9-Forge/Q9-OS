#include <assert.h>
#include "q9errno.h"
#include "../common/route.h"

int main(void)
{
    const uint32_t peer = 0xc0000209, remote = 0xcb007107;
    struct q9_net_interface wifi = {7, 0xc0000202, 0xc0000201, 50, 24, 1};
    struct q9_net_interface wired = {3, 0xc6336402, 0xc6336401, 10, 24, 1};
    struct q9_net_interface links[] = {wifi, wired};
    struct q9_net_route r;
    assert(q9_net_route4(0, 0, peer, 0, &r) == Q9_ERR_NOTRDY);
    assert(q9_net_route4(&wifi, 1, peer, 0, &r) == 0);
    assert(r.interface_id == wifi.id && r.next_hop == peer);
    assert(q9_net_route4(&wired, 1, remote, 0, &r) == 0);
    assert(r.interface_id == wired.id && r.next_hop == wired.gateway);

    /* A directly connected peer takes precedence over a cheaper gateway. */
    assert(q9_net_route4(links, 2, peer, 0, &r) == 0 && r.interface_id == wifi.id);
    assert(q9_net_route4(links, 2, remote, 0, &r) == 0 && r.interface_id == wired.id);
    assert(q9_net_route4(links, 2, remote, wifi.id, &r) == 0 && r.next_hop == wifi.gateway);
    links[1].link_up = 0;
    assert(q9_net_route4(links, 2, remote, 0, &r) == 0 && r.interface_id == wifi.id);
    assert(q9_net_route4(links, 2, remote, wired.id, &r) == Q9_ERR_NOTRDY);
    assert(!r.interface_id && !r.next_hop);
    links[1] = wired;
    links[0].metric = wired.metric;
    assert(q9_net_route4(links, 2, remote, 0, &r) == 0 && r.interface_id == wired.id);
    links[0] = wired;
    links[1] = wifi;
    links[1].metric = wired.metric;
    assert(q9_net_route4(links, 2, remote, 0, &r) == 0 && r.interface_id == wired.id);

    links[0].address = 0xc0000203;
    links[0].prefix = 25;
    links[0].metric = 100;
    assert(q9_net_route4(links, 2, peer, 0, &r) == 0 && r.interface_id == wired.id);
    links[0].address = peer;
    links[0].prefix = 32;
    links[0].metric = 100;
    assert(q9_net_route4(links, 2, peer, 0, &r) == 0 && r.interface_id == wired.id);
    links[0].prefix = 33;
    links[1].gateway = wired.gateway;
    assert(q9_net_route4(links, 2, remote, 0, &r) == Q9_ERR_NOTRDY);
    links[1].gateway = 0;
    assert(q9_net_route4(links, 2, remote, 0, &r) == Q9_ERR_NOTRDY);
    links[1].address = 0;
    assert(q9_net_route4(links, 2, peer, 0, &r) == Q9_ERR_NOTRDY);
    assert(q9_net_route4(0, 1, peer, 0, &r) == Q9_ERR_PARAM);
    assert(q9_net_route4(links, 2, 0xffffffff, 0, &r) == Q9_ERR_PARAM);
    return 0;
}
