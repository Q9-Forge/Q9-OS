/* Exercise the UHCI data queues with deterministic DMA completion. */
#include "../pc_x86/uhci.c"
#include <assert.h>
#include <stdio.h>

static void packet_done(struct data_endpoint *state, unsigned count)
{
    state->td.status = (count - 1) & 0x7ffU;
    state->queue.element = TERMINATE;
}

int main(void)
{
    struct controller *controller = &controllers[0];
    controller->interval[0].next = TERMINATE;
    devices[0] = (struct device){.hc = controller, .speed = Q9_USB_FULL, .packet = 8};
    assert(!bulk_endpoint(NULL, 1, 0x81, 8));
    assert(!bulk_endpoint(NULL, 1, 0x01, 8));
    assert(bulk_endpoint(NULL, 1, 0x81, 8) < 0);
    assert(bulk_endpoint(NULL, 1, 0x00, 8) < 0);

    uint8_t buffer[20] = {0};
    unsigned actual = 0;
    assert(!submit(NULL, 1, 0x81, buffer, sizeof(buffer)));
    struct data_endpoint *in = find_endpoint(controller, 1, 0x81);
    assert(in->chunk == 8 && (in->td.token & 0xff) == PID_IN);
    assert(!complete(NULL, 1, 0x81, &actual));
    in->packet[0] = 11;
    packet_done(in, 8);
    assert(!complete(NULL, 1, 0x81, &actual) && in->toggle == 1);
    in->packet[0] = 22;
    packet_done(in, 3);
    assert(complete(NULL, 1, 0x81, &actual) == 1 && actual == 11);
    assert(buffer[0] == 11 && buffer[8] == 22 && in->toggle == 0);

    assert(!submit(NULL, 1, 0x01, buffer, 11));
    struct data_endpoint *out = find_endpoint(controller, 1, 0x01);
    assert(out->packet[0] == 11 && out->chunk == 8 && (out->td.token & 0xff) == PID_OUT);
    packet_done(out, 8);
    assert(!complete(NULL, 1, 0x01, &actual));
    assert(out->packet[0] == 22 && out->chunk == 3 && out->toggle == 1);
    packet_done(out, 2);
    assert(complete(NULL, 1, 0x01, &actual) < 0 && !out->buffer);
    assert(!submit(NULL, 1, 0x01, buffer, 8));
    packet_done(out, 8);
    assert(complete(NULL, 1, 0x01, &actual) == 1 && actual == 8);
    puts("PASS UHCI bulk IN short packet and multi-packet OUT");
}
