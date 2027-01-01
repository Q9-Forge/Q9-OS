/* Process identity, ownership, priorities, Fork and Chain. Case fragment included inside q9a_exception's switch. */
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
        if (!target || target->state==Q9A_ZOMBIE) break;
        uint32_t error=q9_set_priority(current->owner,superuser(current->owner),
            target->owner,b,&target->priority,&target->age);
        if (error) { f->x[0]=(uint64_t)-(int64_t)error; break; }
        if(target->state==Q9A_READY) set_state(target,Q9A_READY);
        f->x[0]=0; break;
    }
    case Q9A_SUSER: {
        f->x[0]=(uint64_t)-225;
        if (b || a>UINT32_MAX) break;
        uint32_t module_owner=q9a_read32(current->module->module+8);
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
            if(!retry && io.cancel) io.cancel(io_state,current->pid);
            for (unsigned int i=request.path_count;io.dispatch && !current->module_file && i<32;i++) {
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
            current->signal_queue=(Q9_SignalQueue){0};
            current->signal_mask=current->signal_depth=0;
            current->intercept=current->intercept_data=current->intercept_return=0;
            memset(current->intercepts,0,sizeof(current->intercepts));
            current->io_pending=current->io_legacy=current->read_events=0;
            memset(&current->io_request,0,sizeof(current->io_request));
            current->age=current->priority;
        }
        break;
    }
