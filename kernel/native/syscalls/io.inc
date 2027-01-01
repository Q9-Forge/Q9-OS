/* IOMan services and legacy console calls. Case fragment included inside q9a_exception's switch. */
    case Q9A_I_ATTACH: case Q9A_I_DETACH:
    case Q9A_I_DELETE: case Q9A_I_MAKDIR: case Q9A_I_CREATE: case Q9A_I_CHDIR: case Q9A_I_OPEN: case Q9A_I_DUP: case Q9A_I_CLOSE:
    case Q9A_I_READ: case Q9A_I_WRITE: case Q9A_I_READLN: case Q9A_I_WRITLN:
    case Q9A_I_SEEK: case Q9A_I_GETSTT: case Q9A_I_SETSTT: {
        struct q9a_io_request r = {.service = (uint32_t)operation, .pid = current->pid, .path = a};
        char name[256];
        if (operation == Q9A_I_ATTACH || operation == Q9A_I_DELETE || operation == Q9A_I_MAKDIR || operation == Q9A_I_CREATE || operation == Q9A_I_OPEN || operation == Q9A_I_CHDIR) {
            if (!user_string(name, (const char *)a, sizeof(name))) { f->x[0] = (uint64_t)-225; break; }
            r.buffer = (uintptr_t)name; r.argument = b;
            if (operation==Q9A_I_CREATE || operation==Q9A_I_MAKDIR) {
                if (f->x[2]>UINT32_MAX || f->x[3]>UINT32_MAX) { f->x[0]=(uint64_t)-225; break; }
                r.count=f->x[2]; r.path=f->x[3];
            }
        } else if (operation >= Q9A_I_READ && operation <= Q9A_I_WRITLN) {
            r.buffer = b; r.count = f->x[2];
            if (r.count > Q9A_MAX_IO || !user_range((void *)b, (size_t)r.count, operation == Q9A_I_READ || operation == Q9A_I_READLN)) {
                f->x[0] = (uint64_t)-225; break;
            }
        } else {
            r.argument = b;
            if (operation==Q9A_I_SETSTT && (b==Q9A_SS_SIZE || b==Q9A_SS_ATTR || b==Q9A_SS_SSIG ||
                    b==Q9A_SS_SND_FORMAT || b==Q9A_SS_SND_VOLUME ||
                    b==Q9A_SS_SND_MASTER || b==Q9A_SS_SND_OUTPUT)) {
                if (f->x[2]>UINT32_MAX) { f->x[0]=(uint64_t)-225; break; }
                r.count=f->x[2];
            }
            if ((operation==Q9A_I_GETSTT || operation==Q9A_I_SETSTT) && Q9A_SS_BUFFERED(b)) {
                r.buffer=f->x[2];r.count=f->x[3];
                if (!r.count || r.count>Q9A_SS_BUFFER_MAX ||
                    !user_range((void *)(uintptr_t)r.buffer,r.count,operation==Q9A_I_GETSTT)) {
                    f->x[0]=(uint64_t)-225;break;
                }
            }
            if (operation==Q9A_I_SETSTT && b==Q9A_SS_RENAME) {
                r.buffer=f->x[2];r.count=f->x[3];
                if(r.count!=sizeof(struct q9a_rename) || !user_range((void *)(uintptr_t)r.buffer,r.count,0)) {
                    f->x[0]=(uint64_t)-225;break;
                }
            }
            if ((operation == Q9A_I_GETSTT || operation == Q9A_I_SETSTT) && b == Q9A_SS_PATHOPT) {
                r.buffer = f->x[2]; r.count = f->x[3];
                if (r.count != sizeof(struct q9a_scf_path_options) ||
                    !user_range((void *)(uintptr_t)r.buffer, (size_t)r.count, operation == Q9A_I_GETSTT)) {
                    f->x[0] = (uint64_t)-225; break;
                }
            }
        }
        if (operation==Q9A_I_GETSTT && (b==Q9A_SS_DISPLAY_INFO || b==Q9A_SS_GPLIST || b==Q9A_SS_GPGROUP ||
                b==Q9A_SS_CANVAS_MOUSE || b==Q9A_SS_CANVAS_SIZE || b==Q9A_SS_CANVAS_TEXT || b==Q9A_SS_MOUSE)) {
            size_t size=b==Q9A_SS_DISPLAY_INFO?sizeof(struct q9a_display_info):
                b==Q9A_SS_GPLIST?sizeof(struct q9a_gp_list):
                (b==Q9A_SS_GPGROUP || b==Q9A_SS_CANVAS_SIZE || b==Q9A_SS_CANVAS_TEXT)?sizeof(uint32_t):
                b==Q9A_SS_CANVAS_MOUSE?sizeof(struct q9a_canvas_mouse):sizeof(struct q9a_mouse_state);
            r.buffer=f->x[2];r.count=f->x[3];
            if(r.count!=size || (r.buffer&(b==Q9A_SS_GPLIST?7:3)) || !user_range((void *)(uintptr_t)r.buffer,size,1)) {
                f->x[0]=(uint64_t)-225;break;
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
        /* Writes wait too, a terminal may have to be read by another process first. */
        if (n == Q9A_IO_AGAIN && operation >= Q9A_I_READ && operation <= Q9A_I_WRITLN) {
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
        if (b <= Q9A_MAX_IO && user_range((const void *)a, (size_t)b, 0)) {
            struct q9a_io_request r = {.service = Q9A_I_WRITE, .pid = current->pid, .path = 1, .buffer = a, .count = b};
            int64_t n = io_service(&r);
            if (n == Q9A_IO_AGAIN) {
                current->io_request = r; current->io_request.token=current->service_token;current->io_pending = 1; current->io_legacy = 0; current->read_events = 0;
                set_state(current,Q9A_READING);
            }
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
