/* Module load/link and reference release. Case fragment included inside q9a_exception's switch. */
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
