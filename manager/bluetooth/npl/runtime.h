#ifndef Q9_NIMBLE_RUNTIME_H
#define Q9_NIMBLE_RUNTIME_H

#include <stdbool.h>
#include <stdint.h>

/* One runtime per host. Enter/leave must serialize both workers, support
 * nesting and prevent preemption inside the protected region. Wait must
 * yield to the transport worker, even when the host waits for an HCI reply.
 * Use one monotonic millisecond clock for all operations. */
struct q9_nimble_runtime {
    void *context;
    uint32_t (*millis)(void *);
    void *(*task)(void *);
    uint32_t (*enter)(void *);
    void (*leave)(void *, uint32_t);
    bool (*in_critical)(void *);
    void (*wait)(void *);
};

int q9_nimble_runtime_start(const struct q9_nimble_runtime *);
void q9_nimble_runtime_poll(void);

#endif
