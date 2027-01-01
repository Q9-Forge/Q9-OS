#ifndef Q9_NIMBLE_NPL_OS_H
#define Q9_NIMBLE_NPL_OS_H

#include <stdbool.h>
#include <stdint.h>

#define BLE_NPL_OS_ALIGNMENT 4
#define BLE_NPL_TIME_FOREVER UINT32_MAX

typedef uint32_t ble_npl_time_t;
typedef int32_t ble_npl_stime_t;

struct ble_npl_event {
    struct ble_npl_event *next;
    struct ble_npl_eventq *queue;
    ble_npl_event_fn *callback;
    void *arg;
};

struct ble_npl_eventq {
    struct ble_npl_event *first, *last;
};

struct ble_npl_mutex {
    void *owner;
    unsigned depth;
};

struct ble_npl_sem { uint16_t count; };

struct ble_npl_callout {
    struct ble_npl_callout *next;
    struct ble_npl_event event;
    struct ble_npl_eventq *queue;
    uint32_t due;
    bool active;
};

#endif
