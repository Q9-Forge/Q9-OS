/* Bind native process states to the shared scheduler queues. */
static struct process *first_in_queue(uint32_t state)
{ return (void *)q9_sched_first(&process_queues[state]); }

static struct process *next_in_queue(const struct process *p)
{ return (void *)q9_sched_next(&process_queues[p->state], &p->link); }

static void set_state(struct process *p, uint32_t state)
{
    q9_sched_remove(&p->link);
    p->state = state;
    if (!state || state == Q9A_RUNNING || state == Q9A_SUSPENDED) return;
    struct q9_sched_link *queue = &process_queues[state];
    if (state == Q9A_READY)
        q9_sched_insert(queue, &p->queue_node, 0);
    else if (state == Q9A_SLEEPING || state == Q9A_WAITING) {
        p->deadline = state == Q9A_SLEEPING ? p->wake : p->wait_deadline;
        q9_sched_insert(queue, &p->queue_node, 1);
    } else
        q9_sched_append(queue, &p->queue_node);
}

static int may_run(const struct process *p)
{ return q9a_sched_eligible(p->priority, p->age, init_config.min_priority); }

static int ready_eligible(const void *node, const void *context)
{
    (void)context;
    return may_run(node);
}

static void order_ready(void)
{ q9_sched_reorder(&process_queues[Q9A_READY]); }

static void make_ready(struct process *p)
{
    if (p->debug_stopped) return;
    q9_sched_ready(&process_queues[Q9A_READY], &p->queue_node,
                   init_config.min_priority, init_config.max_age, Q9_SCHED_AGE_ELIGIBLE);
    p->state = Q9A_READY;
}

static struct process *pick_ready(int above)
{ return (void *)q9_sched_pick(&process_queues[Q9A_READY], ready_eligible, 0, above); }

static int higher_priority_ready(const struct process *p)
{ return pick_ready(p->priority) != 0; }
