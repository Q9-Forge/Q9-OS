#include "../npl/runtime.h"
#include "nimble/nimble_npl.h"
#include "native_test.h"

struct fixture {
    uint32_t time, depth;
    unsigned ran;
    void *task;
    struct ble_npl_sem *reply;
};

static uint32_t millis(void *context) { return ((struct fixture *)context)->time; }
static void *task_id(void *context) { return ((struct fixture *)context)->task; }
static uint32_t enter(void *context) { return ((struct fixture *)context)->depth++; }

static void leave(void *context, uint32_t depth)
{
    struct fixture *f = context;
    assert(f->depth == depth + 1);
    f->depth = depth;
}

static bool in_critical(void *context) { return ((struct fixture *)context)->depth != 0; }

static void wait(void *context)
{
    struct fixture *f = context;
    assert(!f->depth);
    ++f->time;
    if (f->reply) {
        assert(ble_npl_sem_release(f->reply) == BLE_NPL_OK);
        f->reply = NULL;
    }
}

static void event(struct ble_npl_event *value)
{
    struct fixture *f = ble_npl_event_get_arg(value);
    assert(!in_critical(f));
    ++f->ran;
}

Q9_TEST_PROGRAM
{
    Q9_TEST_BEGIN;
    struct fixture f = {.time = UINT32_MAX - 2};
    f.task = &f;
    const struct q9_nimble_runtime ops = {&f, millis, task_id, enter, leave, in_critical, wait};
    assert(!q9_nimble_runtime_start(&ops));

    struct ble_npl_eventq queue;
    struct ble_npl_event immediate;
    struct ble_npl_callout timer;
    ble_npl_eventq_init(&queue);
    ble_npl_event_init(&immediate, event, &f);
    ble_npl_callout_init(&timer, &queue, event, &f);
    assert(ble_npl_callout_reset(&timer, 4) == BLE_NPL_OK);
    ble_npl_eventq_put(&queue, &immediate);
    ble_npl_eventq_put(&queue, &immediate);
    assert(ble_npl_eventq_get(&queue, 0) == &immediate);
    assert(!ble_npl_eventq_get(&queue, 2));
    assert(ble_npl_callout_remaining_ticks(&timer, f.time) == 2);
    ble_npl_event_run(ble_npl_eventq_get(&queue, 2));
    assert(f.time == 1 && f.ran == 1 && !ble_npl_callout_is_active(&timer));
    assert(ble_npl_callout_reset(&timer, 0) == BLE_NPL_OK);
    ++f.time;
    q9_nimble_runtime_poll();
    assert(ble_npl_event_is_queued(&timer.event));
    ble_npl_callout_stop(&timer);
    assert(ble_npl_eventq_is_empty(&queue));

    struct ble_npl_mutex mutex;
    assert(ble_npl_mutex_init(&mutex) == BLE_NPL_OK);
    assert(ble_npl_mutex_pend(&mutex, 0) == BLE_NPL_OK);
    assert(ble_npl_mutex_pend(&mutex, 0) == BLE_NPL_OK);
    f.task = &mutex;
    assert(ble_npl_mutex_pend(&mutex, 2) == BLE_NPL_TIMEOUT);
    assert(ble_npl_mutex_release(&mutex) == BLE_NPL_BAD_MUTEX);
    f.task = &f;
    assert(ble_npl_mutex_release(&mutex) == BLE_NPL_OK);
    assert(ble_npl_mutex_release(&mutex) == BLE_NPL_OK);
    struct ble_npl_sem sem;
    assert(ble_npl_sem_init(&sem, 0) == BLE_NPL_OK);
    f.reply = &sem;
    assert(ble_npl_sem_pend(&sem, 5) == BLE_NPL_OK);
    assert(ble_npl_sem_pend(&sem, 0) == BLE_NPL_TIMEOUT);
    Q9_TEST_LOG("PASS NimBLE scheduler event queue, timer wrap, mutex and transport wakeup");
    return 0;
}
