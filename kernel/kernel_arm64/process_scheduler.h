/* Timer accounting, wakeups and age-ordered scheduling. Included by runtime.c. */
static void update_waiters(void)
{
    uint64_t now=ticks();
    struct process *p;
    while((p=process_queues[Q9A_SLEEPING].head) && now>=p->wake) {
        p->frame.x[0]=0; make_ready(p);
    }
    while((p=process_queues[Q9A_WAITING].head) && now>=p->wait_deadline) {
        p->frame.x[0]=(uint64_t)(int64_t)-0x70001; p->frame.x[1]=p->frame.x[2]=0;
        make_ready(p);
    }
    for(p=process_queues[Q9A_READING].head;p;) {
        struct process *next=p->queue_next;
        int64_t n=io_service(&p->io_request);
        if(n!=Q9A_IO_AGAIN) {
            uint32_t signal=keyboard_signal(n);
            if(signal) n=-233;
            p->frame.x[0]=(uint64_t)(p->io_legacy?n>0?p->input_byte:-1:n);
            if(signal) p->frame.x[1]=signal;
            if(n>0) p->read_bytes+=(uint64_t)n;
            p->io_pending=0; p->read_events=0; make_ready(p);
            if(signal) (void)queue_signal(p,signal);
        }
        p=next;
    }
}
static struct frame *schedule(void)
{
    for(;;) {
        if(retired_current) {
            system_release(retired_current,sizeof(*retired_current));
            retired_current=0; current=0;
        }
        update_waiters();
        struct process *chosen=process_queues[Q9A_READY].head;
        while(chosen && !may_run(chosen)) chosen=chosen->queue_next;
        if(chosen) {
            uint32_t pid=chosen->pid;
            deliver_signal(chosen);
            if(find_process(pid)!=chosen || chosen->state!=Q9A_READY) continue;
            set_state(chosen,Q9A_RUNNING); chosen->slice_remaining=init_config.slice;
            current=chosen; resumed_at=counter(); return &chosen->frame;
        }
        __asm__ volatile("msr daifclr, #2; wfi; msr daifset, #2" : : : "memory");
    }
}

struct frame *q9a_interrupt(struct frame *frame)
{
    uint64_t entered_at = counter();
    uint32_t token = ticker.acknowledge();
    uint32_t id = token & 1023;
    if (id >= 1020) return frame; /* spurious IRQ: nothing to acknowledge */
    if (id != ticker.interrupt_id) {
        ticker.complete(token); q9a_kernel_fault();
    }
    uint64_t elapsed = 0;
    if (entered_at >= tick_deadline) {
        elapsed = (entered_at - tick_deadline) / ticker.period + 1;
        clock_ticks += elapsed;
        tick_deadline += elapsed * ticker.period;
    }
    ticker.arm(tick_deadline); /* remove the level before end-of-interrupt */
    ticker.complete(token);
    if ((frame->pstate & 15) != 0) return frame; /* resume interrupted EL1 idle */
    current->user_cycles += entered_at - resumed_at;
    update_waiters();
    if (elapsed < current->slice_remaining && may_run(current) && !higher_priority_ready(current)) {
        current->slice_remaining -= (uint32_t)elapsed;
        current->system_cycles += counter() - entered_at;
        resumed_at = counter();
        return frame;
    }
    current->preemptions++;
    current->frame = *frame;
    make_ready(current);
    current->system_cycles += counter() - entered_at;
    return schedule();
}

