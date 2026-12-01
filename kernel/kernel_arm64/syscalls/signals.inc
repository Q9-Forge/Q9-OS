/* Intercepts, signals, waits, sleep and process exit. Case fragment included inside q9a_exception's switch. */
    case Q9A_ICPT:
        f->x[0]=(uint64_t)(int64_t)-225;
        if (!a || (signal_code_address(current,a) && signal_code_address(current,f->x[2]) &&
            (!b || b==(uintptr_t)current->data))) {
            current->intercept=a; current->intercept_data=b?b:(uintptr_t)current->data;
            current->intercept_return=f->x[2]; f->x[0]=0;
        }
        break;
    case Q9A_SIGMASK:
        f->x[0]=(uint64_t)(int64_t)-225;
        if (!a) { current->signal_mask=0; f->x[0]=0; }
        else if (a==1 && current->signal_mask<UINT32_MAX) { current->signal_mask++; f->x[0]=0; }
        else if (a==UINT64_MAX || a==UINT32_MAX) {
            if (current->signal_mask) current->signal_mask--;
            f->x[0]=0;
        }
        break;
    case Q9A_RTE:
        f->x[0]=(uint64_t)(int64_t)-225;
        if (!a && current->signal_depth) {
            struct intercept_context *saved=&current->intercepts[--current->signal_depth];
            current->frame=saved->frame; set_state(current,saved->state==Q9A_READY?Q9A_RUNNING:saved->state);

            current->io_request=saved->request; current->io_pending=saved->pending;
            current->io_legacy=saved->legacy; current->read_events=saved->events;
            if (current->signal_mask) current->signal_mask--;
            if (current->state==Q9A_READING && current->read_events==Q9A_READ_NOTIFY_CHILD && finished_child(current,0)) {
                io.cancel(io_state,current->pid);
                if(current->io_pending==2) current->frame.pc+=4;
                current->frame.x[0]=(uint64_t)(int64_t)Q9A_READ_CHILD;
                current->io_pending=current->read_events=0; set_state(current,Q9A_RUNNING);
            }
        }
        break;
    case Q9A_WAITID:
        f->x[0]=(uint64_t)(int64_t)-225;
        if (!a || a>UINT32_MAX || b>UINT32_MAX || f->x[2]>Q9A_WT_RELEASE) break;
        {
            struct process *child=find_process((uint32_t)a);
            if (!child || child->parent!=current->pid) { f->x[0]=(uint64_t)(int64_t)-224; break; }
            if (f->x[2]) {
                if (f->x[2]==Q9A_WT_RELEASE) { child->exit_signal=0; f->x[0]=0; }
                else if (!b) break;
                else if (child->state==Q9A_ZOMBIE) f->x[0]=(uint64_t)(int64_t)queue_signal(current,(uint32_t)b);
                else { child->exit_signal=(uint32_t)b; f->x[0]=0; }
                break;
            }
            b=f->x[3];
        }
        /* Native blocking WaitID shares Wait's result registers and timeout rules. */
        __attribute__((fallthrough));
    case Q9A_WAIT: {
        f->x[0]=(uint64_t)(int64_t)-225;
        if (a>UINT32_MAX || b>UINT32_MAX) break;
        current->signal_mask=0; current->wait_ticks=(uint32_t)b;
        current->wait_id=operation==Q9A_WAITID;
        uint64_t duration=b & 0x7fffffffU;
        if (b & 0x80000000U) { duration=duration*100/256; if (!duration && (b & 0x7fffffffU)) duration=1; }
        current->wait_deadline=(!b || (b==0x80000000U)) ? UINT64_MAX : ticks()+duration;
        f->x[1]=f->x[2]=0;
        int children=0;
        for (unsigned int i=0;i<process_capacity;i++)
            if (processes[i] && processes[i]->parent==current->pid && (!a || processes[i]->pid==a)) children++;
        f->x[0]=(uint64_t)(int64_t)-226;
        if (!children) break;
        if (current->signal_count) {
            f->x[0]=(uint64_t)(int64_t)(current->wait_id ? -233 : 0);
            if (current->wait_id) f->x[1]=current->signals[current->signal_head];
            f->x[2]=wait_remaining(current); break;
        }
        if (!collect(current,(uint32_t)a)) {
            f->x[0]=0;
            if (b!=Q9A_WAIT_NOHANG) { current->waiting=(uint32_t)a; set_state(current,Q9A_WAITING); }
        }
        break;
    }
    case Q9A_EXIT: end_process(current, (uint32_t)a); break;
    case Q9A_SLEEP:
        if (a <= UINT32_MAX) {
            current->signal_mask=0;
            uint64_t delay=q9a_sleep_delay((uint32_t)a,100);
            f->x[0]=f->x[1]=0;
            if (current->signal_count) f->x[1]=current->signals[current->signal_head];
            else if (!delay) reschedule=1;
            else { current->wake=delay==UINT64_MAX ? UINT64_MAX : ticks()+delay; set_state(current,Q9A_SLEEPING); }
        }
        break;
    case Q9A_YIELD: f->x[0]=0; break;
    case Q9A_SEND: {
        f->x[0]=(uint64_t)(int64_t)-225;
        if (a>UINT32_MAX || !b || b>UINT32_MAX) break;
        struct process *target=a ? find_process((uint32_t)a) : 0;
        if (a) {
            f->x[0]=(uint64_t)(int64_t)-224;
            if (target && target->state!=Q9A_ZOMBIE) {
                int result=send_signal(target,(uint32_t)b);
                if (current->pid==entered_pid && current->state==Q9A_RUNNING) f->x[0]=(uint64_t)(int64_t)result;
            }
        } else {
            int result=0;
            for (unsigned int i=0;i<process_capacity;i++) {
                struct process *p=processes[i];
            if(!p) continue;
                if (p==current || !p->state || p->state==Q9A_ZOMBIE || p->owner!=current->owner) continue;
                int error=send_signal(p,(uint32_t)b); if(error) result=error;
            }
            f->x[0]=(uint64_t)(int64_t)result;
        }
        break;
    }
