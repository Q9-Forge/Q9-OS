/* Intrusive state queues. Included after runtime state and scheduler policy. */
static void dequeue(struct process *p)
{
    if (!p->state || p->state==Q9A_RUNNING || p->state==Q9A_SUSPENDED) return;
    struct process_queue *q=&process_queues[p->state];
    if(p->queue_prev) p->queue_prev->queue_next=p->queue_next; else q->head=p->queue_next;
    if(p->queue_next) p->queue_next->queue_prev=p->queue_prev; else q->tail=p->queue_prev;
    p->queue_prev=p->queue_next=0;
}
static void set_state(struct process *p, uint32_t state)
{
    dequeue(p); p->state=state;
    if(!state || state==Q9A_RUNNING || state==Q9A_SUSPENDED) return;
    struct process_queue *q=&process_queues[state];
    struct process *before=0;
    if(state==Q9A_READY) {
        /* Equal/lower ages belong at the tail, preserving FIFO among ties. */
        if(q->tail && q->tail->age<p->age)
            for(before=q->head;before && before->age>=p->age;before=before->queue_next) { }
    } else if(state==Q9A_SLEEPING || state==Q9A_WAITING) {
        uint64_t deadline=state==Q9A_SLEEPING?p->wake:p->wait_deadline;
        for(before=q->head;before;before=before->queue_next)
            if((state==Q9A_SLEEPING?before->wake:before->wait_deadline)>deadline) break;
    }
    p->queue_next=before; p->queue_prev=before?before->queue_prev:q->tail;
    if(p->queue_prev) p->queue_prev->queue_next=p; else q->head=p;
    if(before) before->queue_prev=p; else q->tail=p;
}
/* Normally aging preserves queue order. Policy changes can require reinsertion. */
static void order_ready(void)
{
    struct process *p=process_queues[Q9A_READY].head;
    while(p) {
        struct process *next=p->queue_next;
        if(p->queue_prev && p->queue_prev->age<p->age) set_state(p,Q9A_READY);
        p=next;
    }
}
static int may_run(const struct process *p)
{ return q9a_sched_eligible(p->priority,p->age,init_config.min_priority); }

static void make_ready(struct process *p)
{
    if(p->debug_stopped) return;
    dequeue(p); p->state=0;
    for(struct process *other=process_queues[Q9A_READY].head;other;other=other->queue_next)
        other->age=q9a_sched_age(other->priority,other->age,init_config.min_priority,init_config.max_age);
    /* Uncapped aging with no minimum is monotonic, including saturation. */
    if(init_config.min_priority || init_config.max_age) order_ready();
    p->age=p->priority; set_state(p,Q9A_READY);
}
static int higher_priority_ready(const struct process *p)
{
    for(struct process *other=process_queues[Q9A_READY].head;other;other=other->queue_next)
        if(may_run(other) && other->priority>p->priority) return 1;
    return 0;
}
