/* EL0 exception handling and native service dispatch. Included by runtime.c. */
struct frame *q9a_exception(struct frame *frame, uint64_t syndrome)
{
    uint64_t entered_at = counter();
    uint32_t entered_pid = current->pid;
    current->user_cycles += entered_at - resumed_at;
    int retry=current->io_pending==2;
    if(retry) { current->last_service=frame->x[8];current->service_token=current->io_request.token;current->io_pending=0; }
    if ((syndrome >> 26) == 0x15 && !retry) {
        current->calls++;current->service_token=current->calls; current->last_service = frame->x[8];
        if (frame->x[8] == Q9A_READ || frame->x[8] == Q9A_WRITE || (frame->x[8] >= Q9A_I_DUP && frame->x[8] <= Q9A_I_CLOSE)) current->io_calls++;
    }
    struct frame original=*frame;
    current->frame = original;
    set_state(current,Q9A_RUNNING);
    struct frame *f = &current->frame;
    uint64_t operation = f->x[8], a = f->x[0], b = f->x[1];
    int reschedule = operation == Q9A_YIELD;
    f->x[0] = (uint64_t)-1;
    if ((syndrome >> 26) != 0x15) {
        q9a_puts("Q9 ARM64: process fault; child terminated\r\n");
        end_process(current, 128 + (uint32_t)(syndrome >> 26));
        return schedule();
    }
    switch (operation) {
    case Q9A_TIME:
        f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_BPADDR;
        if (b || !user_range((void *)a,sizeof(struct q9a_time),1)) break;
        *(struct q9a_time *)a=get_wall(); f->x[0]=0;
        break;
    case Q9A_STIME: {
        int status=set_wall(a,b,f->x[2],f->x[3]);
        f->x[0]=(uint64_t)(int64_t)status;
        if (!status) {
            struct q9a_time now=get_wall();
            f->x[1]=now.seconds; f->x[2]=now.usecs;
            if (!a) f->x[3]&=~(uint64_t)Q9A_SETIME_RTC;
        }
        break;
    }
    case Q9A_I_DELETE: case Q9A_I_MAKDIR: case Q9A_I_CREATE: case Q9A_I_CHDIR: case Q9A_I_OPEN: case Q9A_I_DUP: case Q9A_I_CLOSE:
    case Q9A_I_READ: case Q9A_I_WRITE: case Q9A_I_READLN: case Q9A_I_WRITLN:
    case Q9A_I_SEEK: case Q9A_I_GETSTT: case Q9A_I_SETSTT: {
        struct q9a_io_request r = {.service = (uint32_t)operation, .pid = current->pid, .path = a};
        char name[256];
        if (operation == Q9A_I_DELETE || operation == Q9A_I_MAKDIR || operation == Q9A_I_CREATE || operation == Q9A_I_OPEN || operation == Q9A_I_CHDIR) {
            if (!user_string(name, (const char *)a, sizeof(name))) { f->x[0] = (uint64_t)-225; break; }
            r.buffer = (uintptr_t)name; r.argument = b;
            if (operation==Q9A_I_CREATE || operation==Q9A_I_MAKDIR) {
                if (f->x[2]>UINT32_MAX || f->x[3]>UINT32_MAX) { f->x[0]=(uint64_t)-225; break; }
                r.count=f->x[2]; r.path=f->x[3];
            }
        } else if (operation >= Q9A_I_READ && operation <= Q9A_I_WRITLN) {
            r.buffer = b; r.count = f->x[2];
            if (r.count > 4096 || !user_range((void *)b, (size_t)r.count, operation == Q9A_I_READ || operation == Q9A_I_READLN)) {
                f->x[0] = (uint64_t)-225; break;
            }
        } else {
            r.argument = b;
            if (operation==Q9A_I_SETSTT && (b==Q9A_SS_SIZE || b==Q9A_SS_ATTR)) {
                if (f->x[2]>UINT32_MAX) { f->x[0]=(uint64_t)-225; break; }
                r.count=f->x[2];
            }
            if ((operation == Q9A_I_GETSTT || operation == Q9A_I_SETSTT) && b == Q9A_SS_PATHOPT) {
                r.buffer = f->x[2]; r.count = f->x[3];
                if (r.count != sizeof(struct q9a_scf_path_options) ||
                    !user_range((void *)(uintptr_t)r.buffer, (size_t)r.count, operation == Q9A_I_GETSTT)) {
                    f->x[0] = (uint64_t)-225; break;
                }
            }
        }
        if (operation==Q9A_I_GETSTT && b==Q9A_SS_FD) {
            r.buffer=f->x[2]; r.count=f->x[3];
            if (r.count>256 || !user_range((void *)(uintptr_t)r.buffer,(size_t)r.count,1)) { f->x[0]=(uint64_t)-225; break; }
        }
        if (operation == Q9A_I_GETSTT && b == Q9A_SS_FDINFO) {
            r.buffer = f->x[2]; r.count = f->x[3];
            if (r.count != sizeof(struct q9a_fd_info) ||
                !user_range((void *)(uintptr_t)r.buffer, (size_t)r.count, 1)) {
                f->x[0] = (uint64_t)-225; break;
            }
        }
        if (operation==Q9A_I_READ || operation==Q9A_I_READLN) {
            if (pending_deadly(current)) { f->x[0]=(uint64_t)(int64_t)-233; f->x[1]=pending_deadly(current); break; }
            if (suspended_read(current)) { f->x[0]=(uint64_t)(int64_t)-250; break; }
        }
        int64_t n = io_service(&r);
        if (n == Q9A_IO_AGAIN && (operation == Q9A_I_READ || operation == Q9A_I_READLN)) {
            current->io_request = r; current->io_request.token=current->service_token;current->io_pending = 1; current->io_legacy = 0; current->read_events = 0;
            set_state(current,Q9A_READING);
        } else {
            uint32_t signal=keyboard_signal(n);
            f->x[0] = (uint64_t)(signal ? -233 : n);
            if (signal) { f->x[1]=signal; (void)queue_signal(current,signal); }
            if (n > 0 && (operation == Q9A_I_READ || operation == Q9A_I_READLN)) current->read_bytes += (uint64_t)n;
            if (n > 0 && (operation == Q9A_I_WRITE || operation == Q9A_I_WRITLN)) current->written_bytes += (uint64_t)n;
        }
        break;
    }
    case Q9A_WRITE:
        if (b <= 4096 && user_range((const void *)a, (size_t)b, 0)) {
            struct q9a_io_request r = {.service = Q9A_I_WRITE, .pid = current->pid, .path = 1, .buffer = a, .count = b};
            int64_t n = io_service(&r);
            if (n >= 0) current->written_bytes += (uint64_t)n;
            f->x[0] = (uint64_t)(n==Q9A_IO_AGAIN?n:n<0?-1:n);
        }
        break;
    case Q9A_READ: {
        if (a > Q9A_READ_NOTIFY_CHILD || suspended_read(current)) break;
        if (pending_deadly(current)) { f->x[1]=pending_deadly(current); break; }
        if (a == Q9A_READ_NOTIFY_CHILD && finished_child(current, 0)) {
            f->x[0] = (uint64_t)(int64_t)Q9A_READ_CHILD; break;
        }
        struct q9a_io_request r = {.service = Q9A_I_READ, .pid = current->pid, .path = 0,
            .buffer = (uintptr_t)&current->input_byte, .count = 1};
        int64_t n = io_service(&r);
        if (n == Q9A_IO_AGAIN) {
            current->io_request = r; current->io_request.token=current->service_token;current->io_pending = 1; current->io_legacy = 1;
            current->read_events = (uint32_t)a; set_state(current,Q9A_READING);
        } else {
            if (n > 0) { current->read_bytes++; f->x[0] = current->input_byte; }
            uint32_t signal=keyboard_signal(n);
            if (signal) { f->x[1]=signal; (void)queue_signal(current,signal); }
        }
        break;
    }
    case Q9A_GETSYS: case Q9A_SETSYS: {
        f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_PARAM;
        uint16_t *value=a==Q9A_SYS_MIN_PRIORITY?&init_config.min_priority:
                        a==Q9A_SYS_MAX_AGE?&init_config.max_age:0;
        if (!value || b!=sizeof(*value)) break;
        if (operation==Q9A_GETSYS) { f->x[0]=*value; break; }
        if (!superuser(current->owner)) { f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_PERMIT; break; }
        if (f->x[2]>UINT16_MAX) break;
        *value=(uint16_t)f->x[2];
        if (a==Q9A_SYS_MAX_AGE && *value) for (unsigned int i=0;i<process_capacity;i++) {
            struct process *p=processes[i];
            if(!p) continue;
            if (p->state!=Q9A_READY) continue;
            if (p->priority>*value) p->age=p->priority;
            else if (p->age>*value) p->age=*value;
        }
        order_ready();
        f->x[0]=0; break;
    }
    case Q9A_SSPD: case Q9A_APROC: {
        f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_PARAM;
        if (b || a>UINT32_MAX) break;
        struct process *target=(operation==Q9A_SSPD && !a)?current:find_process((uint32_t)a);
        f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_IPRCID;
        if (!target || target->state==Q9A_ZOMBIE || (operation==Q9A_APROC && target==current)) break;
        if (!superuser(current->owner) && current->owner!=target->owner) {
            if (operation==Q9A_APROC) f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_PERMIT;
            break;
        }
        if (target->state==Q9A_READING || target->io_pending==2) {
            interrupt_reads(target,0);
        } else if (target->state==Q9A_WAITING) {
            target->frame.x[0]=target->frame.x[1]=0;
            target->frame.x[2]=wait_remaining(target); target->waiting=0;
        } else if (target->state==Q9A_SLEEPING) target->frame.x[0]=target->frame.x[1]=0;
        if (operation==Q9A_SSPD) set_state(target,Q9A_SUSPENDED);
        else make_ready(target);
        f->x[0]=0; break;
    }
    case Q9A_SRQMEM: {
        f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_PARAM; f->x[1]=0;
        if (!a || a>UINT32_MAX || b>UINT16_MAX) break;
        if (b) { f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_NORAM; break; }
        struct user_block *slot=0;
        for (unsigned int i=0;i<Q9A_MAX_MEMORY_BLOCKS;i++)
            if (!current->blocks[i].address) { slot=&current->blocks[i]; break; }
        f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_MEMFUL;
        if (!slot) break;
        size_t size=a==UINT32_MAX?Q9X_ArenaLargestFree(arena):(size_t)a;
        if(!size && reclaim_modules()) size=Q9X_ArenaLargestFree(arena);
        if(!size) { f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_MEMFUL; break; }
        void *address=0;
        uint32_t error=module_alloc(&size,&address);
        if (error) { f->x[0]=(uint64_t)(int64_t)-(int)error; break; }
        memset(address,0,size);
        *slot=(struct user_block){address,size};
        f->x[0]=(uintptr_t)address; f->x[1]=size; break;
    }
    case Q9A_SRTMEM: {
        f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_BPADDR;
        if (b>UINT32_MAX) break;
        if (!b) { f->x[0]=0; break; }
        size_t size=((size_t)b+Q9X_ARENA_GRANULE-1)&~(size_t)(Q9X_ARENA_GRANULE-1);
        for (unsigned int i=0;i<Q9A_MAX_MEMORY_BLOCKS;i++) {
            struct user_block *block=&current->blocks[i];
            if ((uintptr_t)block->address!=a || block->size!=size) continue;
            uint32_t error=Q9X_ArenaFree(arena,block->address,block->size);
            if (!error) { cancel_block_reads(current,block); *block=(struct user_block){0}; }
            f->x[0]=(uint64_t)(int64_t)-(int)error; break;
        }
        break;
    }
    case Q9A_ID: {
        f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_BPADDR;
        if (b || !user_range((void *)a,sizeof(struct q9a_identity),1)) break;
        struct q9a_identity identity={.pid=current->pid,.priority=current->priority,
            .age=current->age,.schedule=0,.owner=current->owner};
        memcpy((void *)a,&identity,sizeof(identity)); f->x[0]=0; break;
    }
    case Q9A_SPRIOR: {
        f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_IPRCID;
        struct process *target=a<=UINT32_MAX?find_process((uint32_t)a):0;
        if (!target || target->state==Q9A_ZOMBIE ||
            (!superuser(current->owner) && current->owner!=target->owner)) break;
        if (b>UINT16_MAX) { f->x[0]=(uint64_t)-225; break; }
        target->priority=target->age=(uint16_t)b;
        if(target->state==Q9A_READY) set_state(target,Q9A_READY);
        f->x[0]=0; break;
    }
    case Q9A_SUSER: {
        f->x[0]=(uint64_t)-225;
        if (b || a>UINT32_MAX) break;
        uint32_t module_owner=read32(current->module->module+8);
        f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_PERMIT;
        if (superuser(current->owner) || superuser(module_owner) || a==module_owner) {
            current->owner=(uint32_t)a; f->x[0]=0;
        }
        break;
    }
    case Q9A_CHAIN: case Q9A_FORK: {
        struct q9a_fork_request request;
        char name[256]; unsigned char parameters[Q9A_MAX_PARAMS];
        f->x[0]=(uint64_t)-225;
        if (b || !user_range((const void *)a,sizeof(request),0)) {
            if (operation==Q9A_CHAIN) end_process(current,Q9_ERR_PARAM);
            break;
        }
        memcpy(&request,(const void *)a,sizeof(request));
        if (request.param_size>Q9A_MAX_PARAMS || request.mem_size>Q9A_MAX_EXTRA_MEMORY ||
            request.path_count>32 || request.orphan ||
            ((request.type_lang>>8) && (request.type_lang>>8)!=Q9X_MT_PROGRAM) ||
            ((request.type_lang&255) && (request.type_lang&255)!=1) ||
            !user_string(name,(const char *)(uintptr_t)request.mod_name,sizeof(name)) ||
            (request.param_size && !user_range((const void *)(uintptr_t)request.params,request.param_size,0))) {
            if (operation==Q9A_CHAIN) end_process(current,Q9_ERR_PARAM);
            break;
        }
        if (request.param_size) memcpy(parameters,(const void *)(uintptr_t)request.params,request.param_size);
        if (operation==Q9A_FORK) f->x[0]=(uint64_t)(int64_t)spawn(name,parameters,&request,current->pid);
        else {
            /* Chain never returns: errors are reported to the parent as exit status. */
            /* Retried disk loads own a temporary path and pending request.
               Cancel old reads once; close surplus paths before acquisition. */
            if(!retry) io.cancel(io_state,current->pid);
            for (unsigned int i=request.path_count;!current->module_file && i<32;i++) {
                struct q9a_io_request close={.service=Q9A_I_CLOSE,.pid=current->pid,.path=i};
                int64_t closed=io_service(&close);
                if(closed==Q9A_IO_AGAIN) { f->x[0]=(uint64_t)(int64_t)Q9A_IO_AGAIN;break; }
            }
            if((int64_t)f->x[0]==Q9A_IO_AGAIN) break;
            Q9X_ModDirEntry *module=0;current->chain_loading=1;
            uint32_t error=find_program(name,1,&module);current->chain_loading=0;
            if(error==256) { f->x[0]=(uint64_t)(int64_t)Q9A_IO_AGAIN;break; }
            if (error) { end_process(current,error); break; }
            (void)unlink_module(current->module); current->module=0;
            free_process_memory(current);
            set_primary(current,module);
            if (request.priority) current->priority=request.priority;
            int prepared=prepare_program(current,module,parameters,&request);
            if (prepared) { end_process(current,(uint32_t)-prepared); break; }
            current->signal_head=current->signal_count=current->signal_mask=current->signal_depth=0;
            current->intercept=current->intercept_data=current->intercept_return=0;
            memset(current->intercepts,0,sizeof(current->intercepts));
            current->io_pending=current->io_legacy=current->read_events=0;
            memset(&current->io_request,0,sizeof(current->io_request));
            current->age=current->priority;
        }
        break;
    }
    case Q9A_LINK: case Q9A_LOAD: {
        char name[256]; Q9X_ModDirEntry *module=0;
        f->x[0]=(uint64_t)(int64_t)-225;
        uint64_t selector=operation==Q9A_LINK ? b&~(uint64_t)Q9A_LINK_KEEP : b;
        if (selector>UINT16_MAX || !user_string(name,(const char *)a,sizeof(name)) || !name[0]) break;
        int retain=(operation==Q9A_LOAD && (b&Q9A_LOAD_KEEP)) || (operation==Q9A_LINK && (b&Q9A_LINK_KEEP));
        if((retain || (operation==Q9A_LOAD && (b&Q9A_LOAD_STICKY))) && !superuser(current->owner)) { f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_PERMIT; break; }
        struct module_reference *spare=0;
        if(!retain && !(spare=system_allocate(sizeof(*spare)))) {
            f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_MEMFUL; break;
        }
        uint32_t error;
        if (operation==Q9A_LOAD) {
            error=load_module_file(name,(uint32_t)b&~Q9A_LOAD_KEEP,&module);
        }
        else {
            error=Q9X_ModDirFind(&directory,name,(uint16_t)(selector>>8),&module);
            if(!error && (selector&255) && (selector&255)!=module->info.language) error=Q9_ERR_MNF;
            if(!error) error=link_module(module);
        }
        if(error) {
            if(spare) system_release(spare,sizeof(*spare));
            f->x[0]=(uint64_t)(int64_t)-(int)error; break;
        }
        if(retain) module_state[module-modules].retained++;
        else {
            uint32_t slot=(uint32_t)(module-modules);
            struct module_reference *ref=current->module_links;
            while(ref && ref->slot!=slot) ref=ref->next;
            if(ref) { ref->count++; system_release(spare,sizeof(*spare)); }
            else { spare->slot=slot; spare->count=1; spare->next=current->module_links; current->module_links=spare; }
        }
        f->x[0]=(uintptr_t)module->module; f->x[1]=module->info.exec_offset?(uintptr_t)module->module+module->info.exec_offset:0;
        break;
    }
    case Q9A_UNLINK: case Q9A_UNLOAD: {
        f->x[0]=(uint64_t)(int64_t)-221;
        Q9X_ModDirEntry *module=0;
        if(operation==Q9A_UNLINK) module=Q9X_ModDirAt(&directory,(const uint8_t *)a);
        else {
            char name[256];
            if(!user_string(name,(const char *)a,sizeof(name))) { f->x[0]=(uint64_t)(int64_t)-225; break; }
            (void)Q9X_ModDirFind(&directory,name,0,&module);
        }
        if(b || !module) break;
        struct module_reference **previous=&current->module_links;
        while(*previous && (*previous)->slot!=(uint32_t)(module-modules)) previous=&(*previous)->next;
        if(*previous) {
            struct module_reference *ref=*previous;
            if(!--ref->count) { *previous=ref->next; system_release(ref,sizeof(*ref)); }
        }
        else if(operation==Q9A_UNLOAD && superuser(current->owner) && module_state[module-modules].retained)
            module_state[module-modules].retained--;
        else {
            if(operation==Q9A_UNLOAD || sticky_module(module)) {
                if (module->link_count || (module->info.type!=Q9X_MT_PROGRAM &&
                    !(module->group && module->info.type==Q9X_MT_DATA)))
                    f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_MODBSY;
                else if (!superuser(current->owner)) f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_PERMIT;
                else if (sticky_module(module)) f->x[0]=(uint64_t)(int64_t)-(int)unload_idle_sticky(module);
                else if (module->group) f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_MODBSY;
                else { retire_boot_program(module); f->x[0]=0; }
            }
            break;
        }
        int was_boot_program=!module->group && module->info.type==Q9X_MT_PROGRAM;
        uint32_t error=unlink_module(module);
        if(!error && operation==Q9A_UNLOAD && was_boot_program && !module->link_count && !sticky_module(module))
            retire_boot_program(module);
        f->x[0]=(uint64_t)(int64_t)-(int)error;
        break;
    }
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
    case Q9A_MEMORY:
        if (user_range((void *)a, sizeof(struct q9a_memory), 1)) {
            struct q9a_memory info = {arena->total_size, arena->free_size, Q9X_ArenaLargestFree(arena)};
            memcpy((void *)a, &info, sizeof(info)); f->x[0] = 0;
        }
        break;
    case Q9A_MEMMAP: {
        Q9X_ArenaBlock *block = arena->free_list;
        for (uint64_t i = 0; i < a && block; i++) block = block->next;
        if (block && user_range((void *)b, sizeof(struct q9a_segment), 1)) {
            struct q9a_segment segment = {(uintptr_t)block, block->size};
            memcpy((void *)b, &segment, sizeof(segment)); f->x[0] = 0;
        }
        break;
    }
    case Q9A_MODULE_READ:
        if (user_range((void *)a, sizeof(struct q9a_module_read), 0)) {
            struct q9a_module_read request;
            memcpy(&request, (void *)a, sizeof(request));
            Q9X_ModDirEntry *m=module_at_index(request.index);
            if (m && request.length <= 4096) {
                if (request.offset <= m->info.size && request.length <= m->info.size - request.offset &&
                    user_range((void *)(uintptr_t)request.buffer, request.length, 1)) {
                    memcpy((void *)(uintptr_t)request.buffer, m->module + request.offset, request.length);
                    f->x[0] = 0;
                }
            }
        }
        break;
    case Q9A_MODULE: {
        Q9X_ModDirEntry *m=module_at_index(a);
        if (m && user_range((void *)b, sizeof(struct q9a_module), 1)) {
            struct q9a_module info;
            memset(&info, 0, sizeof(info));
            info.address = (uintptr_t)m->module; info.size = m->info.size;
            info.links = (uint32_t)module_links(m); info.type = m->info.type; info.data_size = m->info.data_size;
            info.owner = read32(m->module + 8); info.access = (uint16_t)read32(m->module + 0x10);
            info.attrrev = (uint16_t)((read32(m->module+0x14)&255U) | (uint32_t)m->info.attributes<<8);
            info.edition = m->info.edition; info.language = m->info.language;
            const char *name = Q9X_ModDirName(m);
            for (unsigned int i = 0; i < sizeof(info.name) - 1 && name[i]; i++) info.name[i] = name[i];
            memcpy((void *)b, &info, sizeof(info)); f->x[0] = 0;
        }
        break;
    }
    case Q9A_PROCESS: {
        unsigned int n = 0;
        for (unsigned int i = 0; i < process_capacity; i++) {
            struct process *p = processes[i];
            if(!p) continue;
            if (!p->state) continue;
            if (n++ != a || !user_range((void *)b, sizeof(struct q9a_process), 1)) continue;
            struct q9a_process info;
            memset(&info, 0, sizeof(info));
            info.pid = p->pid; info.parent = p->parent; info.owner=p->owner; info.priority=p->priority; info.queue_age=p->age;
            info.state = p == current ? Q9A_RUNNING : p->state;
            info.status = p->status; info.memory = p->stack_size + p->data_allocation_size;
            for (unsigned int j=0;j<Q9A_MAX_MEMORY_BLOCKS;j++) info.memory+=p->blocks[j].size;
            info.module_address = p->module_address;
            info.calls = p->calls; info.io_calls = p->io_calls; info.preemptions = p->preemptions;
            info.user_ticks = p->user_cycles / (counter_frequency / 100);
            info.system_ticks = p->system_cycles / (counter_frequency / 100);
            info.age_ticks = (counter() - p->created_at) / (counter_frequency / 100);
            info.last_service = p->last_service; info.read_bytes = p->read_bytes;
            info.written_bytes = p->written_bytes;
            const char *name = p->module_name;
            for (unsigned int j = 0; j < sizeof(info.name) - 1 && name[j]; j++) info.name[j] = name[j];
            memcpy((void *)b, &info, sizeof(info)); f->x[0] = 0; break;
        }
        break;
    }
    case Q9A_DIRECTORIES: {
        if(!b && user_range((void *)a,sizeof(struct q9a_directories),1)) {
            struct q9a_io_request r={.service=Q9A_DIRECTORIES,.pid=current->pid,.buffer=a,.count=sizeof(struct q9a_directories)};
            f->x[0]=(uint64_t)io_service(&r);
        }
        break;
    }
    case Q9A_TICKS: f->x[0] = ticks(); break;
    case Q9A_POWER:
        q9a_puts(a ? "Rebooting.\r\n" : "Shutting down.\r\n");
        q9a_power(a ? 0x84000009 : 0x84000008); break;
    default: break;
    }
    if(retry && current->pid==entered_pid && current->state && current->state==Q9A_RUNNING &&
        (int64_t)f->x[0]!=Q9A_IO_AGAIN && io.ready(io_state,current->pid,current->service_token)>=0) {
        io.cancel(io_state,current->pid);discard_module_file(current);
    }
    if(current->pid==entered_pid && current->state && ((int64_t)f->x[0]==Q9A_IO_AGAIN || (current->state==Q9A_READING && current->io_pending==1)) && io.ready(io_state,current->pid,current->service_token)>=0) {
        current->frame=original;current->frame.pc-=4;
        current->io_request=(struct q9a_io_request){.service=(uint32_t)operation,.pid=current->pid,.token=current->service_token};
        if(operation>=Q9A_I_READ && operation<=Q9A_I_WRITLN) {
            current->io_request.buffer=original.x[1];current->io_request.count=original.x[2];
        } else if(operation==Q9A_LOAD || operation==Q9A_I_OPEN || operation==Q9A_I_CREATE || operation==Q9A_I_CHDIR ||
                  operation==Q9A_I_MAKDIR || operation==Q9A_I_DELETE) {
            current->io_request.buffer=original.x[0];current->io_request.count=1;
        } else if(operation==Q9A_WRITE) {
            current->io_request.buffer=original.x[0];current->io_request.count=original.x[1];
        } else if(operation==Q9A_FORK || operation==Q9A_CHAIN) {
            current->io_request.buffer=original.x[0];current->io_request.count=sizeof(struct q9a_fork_request);
        }
        if(operation!=Q9A_READ) current->read_events=0;
        current->io_pending=2;set_state(current,Q9A_READING);
    }
    if (current->pid==entered_pid && current->state && current->state!=Q9A_ZOMBIE) deliver_signal(current);
    if (current->pid == entered_pid && current->state) current->system_cycles += counter() - entered_at;
    /* A completed service keeps its remaining time slice. Blocking, explicit
       yield and timer IRQs choose another process; simple console operations
       must not wait behind every CPU-bound job on each byte. */
    if (current->pid == entered_pid && current->state == Q9A_RUNNING) {
        if (!reschedule && may_run(current) && !higher_priority_ready(current)) { resumed_at=counter(); return &current->frame; }
        make_ready(current);
    }
    return schedule();
}
