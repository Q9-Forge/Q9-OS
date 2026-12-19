/* Module load/link and reference release. Case fragment included inside q9a_exception's switch. */
    case Q9A_LINK: case Q9A_LOAD: {
        char name[256]; Q9X_ModDirEntry *module=0;
        f->x[0]=(uint64_t)(int64_t)-225;
        uint64_t selector=operation==Q9A_LINK ? b&~(uint64_t)Q9A_LINK_KEEP : b;
        if (selector>UINT16_MAX || !user_string(name,(const char *)a,sizeof(name)) || !name[0]) break;
        /* KEEP bits remain accepted for old binaries; every explicit link now
           has OS-9 lifetime. The loader also checks privileges on each I/O module. */
        if(operation==Q9A_LOAD && (b&Q9A_LOAD_STICKY) && !superuser(current->owner)) {
            f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_PERMIT; break;
        }
        uint32_t error;
        if (operation==Q9A_LOAD) {
            error=load_module_file(name,(uint32_t)b&~Q9A_LOAD_KEEP,&module);
        }
        else {
            Q9_Link link;
            error=q9_link(&directory,name,(uint16_t)(selector>>8),
                          (uint8_t)selector,module_link_error,&link);
            if (!error) module=link.entry;
        }
        if(error) { f->x[0]=(uint64_t)(int64_t)-(int)error; break; }
        module_state[module-modules].explicit_links++;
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
        if(module_state[module-modules].explicit_links) {
            /* Explicit links are global, but still require module read access. */
            if(!module_readable(module,current->owner) || (io_module_type(module->info.type) && !superuser(current->owner))) {
                f->x[0]=(uint64_t)(int64_t)-(int)Q9_ERR_PERMIT;break;
            }
            module_state[module-modules].explicit_links--;
        } else {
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
