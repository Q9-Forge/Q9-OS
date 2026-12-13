/* Memory, module and process snapshots. Case fragment included inside q9a_exception's switch. */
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
    case Q9A_PATH_REPORT: {
        if (a>UINT32_MAX || f->x[2]>Q9A_PATH_LOCAL || f->x[3]>UINT32_MAX ||
            !user_range((void *)b,sizeof(struct q9a_path_info),1)) {
            f->x[0]=(uint64_t)-225;
            break;
        }
        struct q9a_path_info info={0};
        struct q9a_io_request r={.service=Q9A_PATH_REPORT,.pid=current->pid,.path=a,
            .argument=f->x[2] | (f->x[3]<<32),.buffer=(uintptr_t)&info,.count=sizeof info};
        int64_t rc=io_service(&r);
        if (rc>0) memcpy((void *)b,&info,sizeof info);
        f->x[0]=(uint64_t)rc;
        break;
    }
    case Q9A_DEVICE: {
        if (a>UINT32_MAX || !user_range((void *)b,sizeof(struct q9a_device_info),1)) {
            f->x[0]=(uint64_t)-225;
            break;
        }
        f->x[0]=0;
        for (uint32_t i=(uint32_t)a;i<directory.capacity;i++) {
            const Q9X_ModDirEntry *m=&modules[i];
            if (!m->module || m->info.type!=Q9X_MT_DESCRIPTOR) continue;
            struct q9a_module_view view={m->module,m->info.size,m->info.exec_offset,m->info.name_offset};
            struct q9a_device_info info={0};
            struct q9a_io_request r={.service=Q9A_DEVICE,.pid=current->pid,
                .argument=(uintptr_t)&view,.buffer=(uintptr_t)&info,.count=sizeof info};
            int64_t rc=io_service(&r);
            if (rc<0) { f->x[0]=(uint64_t)rc; break; }
            memcpy((void *)b,&info,sizeof info);
            f->x[0]=(uint64_t)i+1;
            break;
        }
        break;
    }
    case Q9A_MODULE: {
        Q9X_ModDirEntry *m=module_at_index(a);
        if (m && user_range((void *)b, sizeof(struct q9a_module), 1)) {
            struct q9a_module info;
            memset(&info, 0, sizeof(info));
            info.address = (uintptr_t)m->module; info.size = m->info.size;
            info.links = (uint32_t)module_links(m); info.type = m->info.type; info.data_size = m->info.data_size;
            info.owner = q9a_read32(m->module + 8); info.access = (uint16_t)q9a_read32(m->module + 0x10);
            info.attrrev = (uint16_t)((q9a_read32(m->module+0x14)&255U) | (uint32_t)m->info.attributes<<8);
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
