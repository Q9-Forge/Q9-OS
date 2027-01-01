#include "runtime.h"
#include "nimble/nimble_npl.h"
#include <stddef.h>

static struct q9_nimble_runtime runtime;
static struct ble_npl_callout *timers;

int q9_nimble_runtime_start(const struct q9_nimble_runtime *ops)
{
    if (runtime.millis || !ops || !ops->millis || !ops->task || !ops->enter ||
        !ops->leave || !ops->in_critical || !ops->wait) return -1;
    runtime = *ops;
    return 0;
}

bool ble_npl_os_started(void) { return runtime.millis != NULL; }
void *ble_npl_get_current_task_id(void) { return runtime.task(runtime.context); }
uint32_t ble_npl_hw_enter_critical(void) { return runtime.enter(runtime.context); }
void ble_npl_hw_exit_critical(uint32_t state) { runtime.leave(runtime.context, state); }
bool ble_npl_hw_is_in_critical(void) { return runtime.in_critical(runtime.context); }
ble_npl_time_t ble_npl_time_get(void) { return runtime.millis(runtime.context); }

static bool timeout(uint32_t start, uint32_t ticks)
{
    return ticks != BLE_NPL_TIME_FOREVER && ble_npl_time_get() - start >= ticks;
}

static void wait_tick(void)
{
    q9_nimble_runtime_poll();
    runtime.wait(runtime.context);
}

void ble_npl_time_delay(ble_npl_time_t ticks)
{
    uint32_t start = ble_npl_time_get();
    while (!timeout(start, ticks)) wait_tick();
}

ble_npl_error_t ble_npl_time_ms_to_ticks(uint32_t ms, ble_npl_time_t *ticks)
{
    *ticks = ms;
    return BLE_NPL_OK;
}

ble_npl_error_t ble_npl_time_ticks_to_ms(ble_npl_time_t ticks, uint32_t *ms)
{
    *ms = ticks;
    return BLE_NPL_OK;
}

ble_npl_time_t ble_npl_time_ms_to_ticks32(uint32_t ms) { return ms; }
uint32_t ble_npl_time_ticks_to_ms32(ble_npl_time_t ticks) { return ticks; }

void ble_npl_event_init(struct ble_npl_event *event, ble_npl_event_fn *callback, void *arg)
{
    *event = (struct ble_npl_event){.callback = callback, .arg = arg};
}

void ble_npl_eventq_init(struct ble_npl_eventq *queue)
{
    *queue = (struct ble_npl_eventq){0};
}

static void put(struct ble_npl_eventq *queue, struct ble_npl_event *event)
{
    if (event->queue) return;
    if (queue->last) queue->last->next = event;
    else queue->first = event;
    queue->last = event;
    event->queue = queue;
}

static void remove_event(struct ble_npl_eventq *queue, struct ble_npl_event *event)
{
    if (event->queue != queue) return;
    struct ble_npl_event *previous = NULL;
    for (struct ble_npl_event *current = queue->first; current != event; current = current->next)
        previous = current;
    if (previous) previous->next = event->next;
    else queue->first = event->next;
    if (queue->last == event) queue->last = previous;
    event->queue = NULL;
    event->next = NULL;
}

void ble_npl_eventq_put(struct ble_npl_eventq *queue, struct ble_npl_event *event)
{
    uint32_t state = ble_npl_hw_enter_critical();
    put(queue, event);
    ble_npl_hw_exit_critical(state);
}

void ble_npl_eventq_remove(struct ble_npl_eventq *queue, struct ble_npl_event *event)
{
    uint32_t state = ble_npl_hw_enter_critical();
    remove_event(queue, event);
    ble_npl_hw_exit_critical(state);
}

bool ble_npl_eventq_is_empty(struct ble_npl_eventq *queue)
{
    uint32_t state = ble_npl_hw_enter_critical();
    bool empty = !queue->first;
    ble_npl_hw_exit_critical(state);
    return empty;
}

bool ble_npl_event_is_queued(struct ble_npl_event *event)
{
    uint32_t state = ble_npl_hw_enter_critical();
    bool queued = event->queue != NULL;
    ble_npl_hw_exit_critical(state);
    return queued;
}

void *ble_npl_event_get_arg(struct ble_npl_event *event) { return event->arg; }
void ble_npl_event_set_arg(struct ble_npl_event *event, void *arg) { event->arg = arg; }
void ble_npl_event_run(struct ble_npl_event *event) { event->callback(event); }

struct ble_npl_event *ble_npl_eventq_get(struct ble_npl_eventq *queue, ble_npl_time_t ticks)
{
    uint32_t start = ble_npl_time_get();
    for (;;) {
        q9_nimble_runtime_poll();
        uint32_t state = ble_npl_hw_enter_critical();
        struct ble_npl_event *event = queue->first;
        if (event) remove_event(queue, event);
        ble_npl_hw_exit_critical(state);
        if (event || timeout(start, ticks)) return event;
        runtime.wait(runtime.context);
    }
}

ble_npl_error_t ble_npl_mutex_init(struct ble_npl_mutex *mutex)
{
    *mutex = (struct ble_npl_mutex){0};
    return BLE_NPL_OK;
}

ble_npl_error_t ble_npl_mutex_pend(struct ble_npl_mutex *mutex, ble_npl_time_t ticks)
{
    void *task = ble_npl_get_current_task_id();
    if (!task) return BLE_NPL_ERR_IN_ISR;
    uint32_t start = ble_npl_time_get();
    for (;;) {
        uint32_t state = ble_npl_hw_enter_critical();
        bool acquired = !mutex->owner || mutex->owner == task;
        if (acquired) {
            mutex->owner = task;
            ++mutex->depth;
        }
        ble_npl_hw_exit_critical(state);
        if (acquired) return BLE_NPL_OK;
        if (timeout(start, ticks)) return BLE_NPL_TIMEOUT;
        wait_tick();
    }
}

ble_npl_error_t ble_npl_mutex_release(struct ble_npl_mutex *mutex)
{
    void *task = ble_npl_get_current_task_id();
    uint32_t state = ble_npl_hw_enter_critical();
    bool owned = task && mutex->owner == task;
    if (owned && !--mutex->depth) mutex->owner = NULL;
    ble_npl_hw_exit_critical(state);
    return owned ? BLE_NPL_OK : BLE_NPL_BAD_MUTEX;
}

ble_npl_error_t ble_npl_sem_init(struct ble_npl_sem *sem, uint16_t tokens)
{
    sem->count = tokens;
    return BLE_NPL_OK;
}

ble_npl_error_t ble_npl_sem_pend(struct ble_npl_sem *sem, ble_npl_time_t ticks)
{
    uint32_t start = ble_npl_time_get();
    for (;;) {
        uint32_t state = ble_npl_hw_enter_critical();
        bool acquired = sem->count != 0;
        if (acquired) --sem->count;
        ble_npl_hw_exit_critical(state);
        if (acquired) return BLE_NPL_OK;
        if (timeout(start, ticks)) return BLE_NPL_TIMEOUT;
        wait_tick();
    }
}

ble_npl_error_t ble_npl_sem_release(struct ble_npl_sem *sem)
{
    uint32_t state = ble_npl_hw_enter_critical();
    bool available = sem->count != UINT16_MAX;
    if (available) ++sem->count;
    ble_npl_hw_exit_critical(state);
    return available ? BLE_NPL_OK : BLE_NPL_ERROR;
}

uint16_t ble_npl_sem_get_count(struct ble_npl_sem *sem)
{
    uint32_t state = ble_npl_hw_enter_critical();
    uint16_t count = sem->count;
    ble_npl_hw_exit_critical(state);
    return count;
}

void ble_npl_callout_init(struct ble_npl_callout *timer, struct ble_npl_eventq *queue,
                          ble_npl_event_fn *callback, void *arg)
{
    *timer = (struct ble_npl_callout){.queue = queue};
    ble_npl_event_init(&timer->event, callback, arg);
}

static void remove_timer(struct ble_npl_callout *timer)
{
    if (!timer->active) return;
    struct ble_npl_callout **entry = &timers;
    while (*entry != timer) entry = &(*entry)->next;
    *entry = timer->next;
    timer->active = false;
    timer->next = NULL;
}

void ble_npl_callout_stop(struct ble_npl_callout *timer)
{
    uint32_t state = ble_npl_hw_enter_critical();
    remove_timer(timer);
    if (timer->queue) remove_event(timer->queue, &timer->event);
    ble_npl_hw_exit_critical(state);
}

ble_npl_error_t ble_npl_callout_reset(struct ble_npl_callout *timer, ble_npl_time_t ticks)
{
    if (!timer->queue || ticks > INT32_MAX) return BLE_NPL_EINVAL;
    uint32_t state = ble_npl_hw_enter_critical();
    remove_timer(timer);
    remove_event(timer->queue, &timer->event);
    timer->due = ble_npl_time_get() + (ticks ? ticks : 1);
    timer->next = timers;
    timers = timer;
    timer->active = true;
    ble_npl_hw_exit_critical(state);
    return BLE_NPL_OK;
}

bool ble_npl_callout_is_active(struct ble_npl_callout *timer)
{
    uint32_t state = ble_npl_hw_enter_critical();
    bool active = timer->active;
    ble_npl_hw_exit_critical(state);
    return active;
}

ble_npl_time_t ble_npl_callout_get_ticks(struct ble_npl_callout *timer)
{
    uint32_t state = ble_npl_hw_enter_critical();
    uint32_t due = timer->due;
    ble_npl_hw_exit_critical(state);
    return due;
}

ble_npl_time_t ble_npl_callout_remaining_ticks(struct ble_npl_callout *timer, ble_npl_time_t now)
{
    uint32_t state = ble_npl_hw_enter_critical();
    int32_t remaining = timer->active ? (int32_t)(timer->due - now) : 0;
    ble_npl_hw_exit_critical(state);
    return remaining > 0 ? (uint32_t)remaining : 0;
}

void ble_npl_callout_set_arg(struct ble_npl_callout *timer, void *arg)
{
    ble_npl_event_set_arg(&timer->event, arg);
}

void q9_nimble_runtime_poll(void)
{
    uint32_t state = ble_npl_hw_enter_critical();
    uint32_t now = ble_npl_time_get();
    struct ble_npl_callout **entry = &timers;
    while (*entry) {
        struct ble_npl_callout *timer = *entry;
        if ((int32_t)(now - timer->due) >= 0) {
            *entry = timer->next;
            timer->next = NULL;
            timer->active = false;
            put(timer->queue, &timer->event);
        } else entry = &timer->next;
    }
    ble_npl_hw_exit_critical(state);
}
