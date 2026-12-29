/* Pointer policy lives here. Only the display backend touches scanout. */
static struct q9a_mouse_state mouse;
static unsigned pointer_cols, pointer_rows, drawn_version, drawn_x, drawn_y;
static unsigned drag = WM_COUNT, grab_x, grab_y, resizing;

/* Interpolate only the visible sprite. Input coordinates, button edges and
 * hit testing use the latest report, without fractional motion or filtering.
 * Time comes from the console driver so WINMAN has no platform clock code. */
enum { MOTION_MS = 8 };
static unsigned visible_x, visible_y, start_x, start_y;
static uint64_t motion_start, last_step;
static void snap_pointer(void)
{
    visible_x = mouse.x;
    visible_y = mouse.y;
    motion_start = 0;
}
static void step_pointer(uint64_t now)
{
    if (!motion_start || now == last_step)
        return;
    last_step = now;
    uint64_t elapsed = now - motion_start;
    if (elapsed >= MOTION_MS) {
        snap_pointer();
        return;
    }
    unsigned t = (unsigned)elapsed;
    visible_x = ((MOTION_MS - t) * start_x + t * mouse.x + MOTION_MS / 2) / MOTION_MS;
    visible_y = ((MOTION_MS - t) * start_y + t * mouse.y + MOTION_MS / 2) / MOTION_MS;
}

static unsigned clamp_position(int value, unsigned maximum)
{
    return value < 0 ? 0 : (unsigned)value > maximum ? maximum : (unsigned)value;
}
static unsigned target_at(unsigned x, unsigned y)
{
    if (!shifted_windows())
        return owners[y / ch][x / cw];
    for (unsigned i = WM_COUNT; i; --i) {
        unsigned id = order[i - 1];
        struct window *w = &windows[id];
        struct rect b = pixel_box(w->box, w->dx, w->dy);
        if (shown(id) && x - b.x < b.w && y - b.y < b.h)
            return id;
    }
    return WM_COUNT;
}
static unsigned target_at_pointer(void)
{
    return target_at(mouse.x, mouse.y);
}
static int pointer_grid(void)
{
    if (pointer_cols == cols && pointer_rows == rows)
        return 1;
    int64_t size = q9a_driver_call(&devices.output, Q9D_VIEWPORT, 0, 0);
    if (size <= 0 || !(size & 65535) || !(size >> 16))
        return 0;
    cw = size & 65535;
    ch = size >> 16;
    pointer_cols = cols;
    pointer_rows = rows;
    mouse.x = clamp_position(mouse.x, cols * cw - 1);
    mouse.y = clamp_position(mouse.y, rows * ch - 1);
    snap_pointer();
    drawn_version = 0;
    drag = WM_COUNT;
    return 1;
}
enum { LEFT_EDGE=1, RIGHT_EDGE=2, TOP_EDGE=4, BOTTOM_EDGE=8 };
/* Grid-relative mouse coordinates exclude the physical display margins. */
static struct q9a_canvas_mouse canvas_mouse(unsigned id)
{
    struct window *w = &windows[id];
    struct q9a_canvas_mouse m = {0,0,0,0,w->press_sequence,w->press_x,w->press_y};
    if (!mouse.connected || !surfaces[id].mode || !shown(id) || !pointer_grid() ||
        target_at_pointer() != id || drag != WM_COUNT)
        return m;
    unsigned pad = inset();
    unsigned bw = (w->box.w-2*pad)*cw, bh = (w->box.h-2*pad)*ch, vw, vh;
    wm_fit_canvas(bw, bh, &vw, &vh);
    unsigned x = mouse.x - (w->box.x+pad)*cw - w->dx - (bw-vw)/2;
    unsigned y = mouse.y - (w->box.y+pad)*ch - w->dy - (bh-vh)/2;
    if (x < vw && y < vh) {
        m.inside = 1;
        m.x = x*WM_WIDTH/vw;
        m.y = y*WM_HEIGHT/vh;
        m.buttons = mouse.buttons;
    }
    return m;
}

static unsigned resize_corner(unsigned id, unsigned x, unsigned y)
{
    if (layout!=CUSTOM || id>=units || windows[id].depth || windows[id].maximized)
        return 0;
    struct window *w = &windows[id];
    struct rect b = pixel_box(w->box, w->dx, w->dy);
    unsigned col = (x - b.x) / cw, row = (y - b.y) / ch;
    unsigned edge = !col ? LEFT_EDGE : col + 1 == w->box.w ? RIGHT_EDGE : 0;
    if (row + 1 == w->box.h) edge |= BOTTOM_EDGE;
    /* The top four pixels resize. The rest of the title bar moves. */
    if (!row && (edge || (y - b.y < 4 && !button(id, col)))) edge |= TOP_EDGE;
    return edge;
}
static unsigned resize_key(unsigned edge)
{
    if (!(edge & 3)) return 0xcc04;
    if (!(edge & 12)) return 0xcc03;
    return edge==6 || edge==9 ? 0xcc05 : 0xcc02;
}
static void sync_pointer(void)
{
    struct buffer *b = 0;
    unsigned x = visible_x, y = visible_y;
    if (mouse.connected && pointer_grid()) {
        x = visible_x;
        y = visible_y;
        unsigned id = target_at_pointer();
        mouse.window = id < WM_COUNT ? id + 1 : 0;
        id = target_at(visible_x, visible_y);
        b = lookup(id < WM_COUNT ? windows[id].pointer : 0xcc01);
        if (b && b->format != 0x86)
            b = 0;
        unsigned edge=drag < WM_COUNT ? resizing : resize_corner(id, x, y);
        if (b && edge) {
            struct buffer *cursor = lookup(resize_key(edge));
            if (cursor && cursor->format == 0x86) {
                b = cursor;
                x = x > b->width/2 ? x - b->width/2 : 0;
                y = y > b->height/2 ? y - b->height/2 : 0;
            }
        }
    }
    unsigned version = b ? b->version : 0;
    if (drawn_version == version && (!version || (drawn_x == x && drawn_y == y)))
        return;
    struct wm_pointer p = {x, y, b ? b->width : 0, b ? b->height : 0,
                           b ? b->bytes : 0};
    if (!q9a_driver_call(&devices.output, Q9D_POINTER, (uintptr_t)&p, sizeof p)) {
        drawn_x = p.x;
        drawn_y = p.y;
        drawn_version = version;
    }
}
static uint64_t last_click;

static void update_drag(struct window *w, struct rect next, unsigned dx, unsigned dy)
{
    struct rect old = pixel_box(w->box, w->dx, w->dy);
    struct rect moved = pixel_box(next, dx, dy);
    if ((old.x == moved.x && old.y == moved.y && old.w == moved.w && old.h == moved.h) ||
        overlaps_protected(drag, next, dx, dy))
        return;
    struct rect old_cells = w->box;
    w->box = next;
    w->dx = dx;
    w->dy = dy;
    last_click = 0;
    if (resizing) {
        /* Clip the view without scrolling the backing text on each motion. */
        if (w->col >= width(w)) w->col = width(w) - 1;
        if (w->row >= height(w)) w->row = height(w) - 1;
    }
    for (unsigned r = 0; r < rows; r++)
        if (r - old_cells.y < old_cells.h || r - next.y < next.h)
            map_row(owners[r], r);
    unsigned left = old.x < moved.x ? old.x : moved.x;
    unsigned top = old.y < moved.y ? old.y : moved.y;
    unsigned right = old.x + old.w > moved.x + moved.w ? old.x + old.w : moved.x + moved.w;
    unsigned bottom = old.y + old.h > moved.y + moved.h ? old.y + old.h : moved.y + moved.h;
    compose_pixels((struct rect){left, top, right - left, bottom - top}, WM_COUNT);
}

static void drag_window(unsigned x, unsigned y)
{
    struct window *w = &windows[drag];
    struct rect next = w->box;
    if (!resizing) {
        unsigned px = clamp_position((int)x - (int)grab_x, (cols - next.w) * cw);
        unsigned py = clamp_position((int)y - (int)grab_y, (rows - next.h) * ch);
        next.x = px / cw;
        next.y = py / ch;
        update_drag(w, next, px % cw, py % ch);
        return;
    }
    /* Resize in whole cells around the pixel-aligned origin. */
    if (w->depth)
        return;
    x = clamp_position(((int)x - (int)w->dx) / (int)cw, cols - 1 - !!w->dx);
    y = clamp_position(((int)y - (int)w->dy) / (int)ch, rows - 1 - !!w->dy);
    unsigned min_w = w->area.x + w->area.w + 2, min_h = w->area.y + w->area.h + 2;
    if (min_w < 4) min_w = 4;
    if (min_h < 3) min_h = 3;
    if (resizing & LEFT_EDGE) {
        unsigned end = next.x + next.w;
        next.x = x + min_w > end ? end - min_w : x;
        next.w = end - next.x;
    }
    if (resizing & TOP_EDGE) {
        unsigned end = next.y + next.h;
        next.y = y + min_h > end ? end - min_h : y;
        next.h = end - next.y;
    }
    if (resizing & RIGHT_EDGE) next.w = x + 1 < next.x + min_w ? min_w : x + 1 - next.x;
    if (resizing & BOTTOM_EDGE) next.h = y + 1 < next.y + min_h ? min_h : y + 1 - next.y;
    update_drag(w, next, w->dx, w->dy);
}

static unsigned click_id, click_x, click_y;
static void title_control(unsigned id, unsigned cmd)
{
    struct window *w=&windows[id];
    if (cmd=='_') {
        for (unsigned i=WM_COUNT;i;i--) {
            unsigned other=order[i-1];
            if (other==id || !shown(other)) continue;
            w->minimized=w->hidden=1;
            raise_window(other);
            redraw();
            return;
        }
    } else if (cmd=='X' && id) {
        if (w->owner>1) w->closing=w->owner;
        else escape(id,27,0x24);
    } else if (cmd=='V' || cmd=='M') w->muted=!w->muted;
    else if (cmd=='-' || cmd=='+') {
        w->gain=clamp_position((int)w->gain+(cmd=='+'?10:-10),100);
        w->muted=0;
    }
    if (shown(id)) damage(w->box.x,w->box.y,w->box.w,1);
}
static void title_press(unsigned id,unsigned x,unsigned y,uint64_t now)
{
    struct window *w=&windows[id];
    struct rect box = pixel_box(w->box, w->dx, w->dy);
    unsigned col = (x - box.x) / cw;
    int title = y - box.y < ch;
    unsigned control = title ? button(id, col) : 0;
    if (control) {
        last_click=0;
        title_control(id,control);
        return;
    }
    resizing=resize_corner(id,x,y);
    if (resizing) {
        last_click=0;
        drag=id;
    } else if (title) {
        if (now && last_click && now - last_click < 400 && id == click_id &&
            x / cw == click_x / cw && y / ch == click_y / ch) {
            last_click = 0;
            struct rect b = w->maximized ? w->normal : (struct rect){0,0,cols,rows};
            unsigned dx = w->maximized ? w->normal_dx : 0, dy = w->maximized ? w->normal_dy : 0;
            if (w->depth || overlaps_protected(id, b, dx, dy)) return;
            if (!w->maximized) {
                w->normal = w->box;
                w->normal_dx = w->dx;
                w->normal_dy = w->dy;
            }
            w->maximized = !w->maximized;
            w->dx = dx;
            w->dy = dy;
            place(w, b);
            redraw();
            return;
        }
        last_click = now; click_id = id; click_x = x; click_y = y;
        if (!w->maximized) {
            drag = id;
            grab_x = x - box.x;
            grab_y = y - box.y;
        }
    } else last_click=0;
}
static void poll_mouse(uint64_t now)
{
    step_pointer(now);
    for (unsigned n = 0; n < 32; n++) {
        int64_t event = q9a_driver_call(&devices.input, Q9D_MOUSE, 0, 0);
        if (event < 0)
            break;
        if (!event) {
            snap_pointer();
            mouse.connected = mouse.buttons = mouse.window = 0;
            drag = WM_COUNT;
            continue;
        }
        if (!pointer_grid())
            break;
        int attached = !mouse.connected;
        if (attached) {
            mouse.connected = 1;
            mouse.x = cols * cw / 2;
            mouse.y = rows * ch / 2;
        }
        unsigned previous_buttons = mouse.buttons, old_x = mouse.x, old_y = mouse.y;
        mouse.buttons = event & 7;
        mouse.x = clamp_position((int)mouse.x + (int8_t)(event >> 8), cols * cw - 1);
        mouse.y = clamp_position((int)mouse.y + (int8_t)(event >> 16), rows * ch - 1);
        mouse.wheel += (int8_t)(event >> 24);
        if (!now || attached || previous_buttons != mouse.buttons || drag != WM_COUNT)
            snap_pointer();
        else if (old_x != mouse.x || old_y != mouse.y) {
            start_x = visible_x;
            start_y = visible_y;
            motion_start = now;
        }
        unsigned x = mouse.x / cw, y = mouse.y / ch;
        if (layout != CUSTOM || focus != drag)
            drag = WM_COUNT;
        if (drag < WM_COUNT && (previous_buttons & 1) && !(mouse.buttons & 1)) {
            drag_window(mouse.x, mouse.y);
            drag = WM_COUNT;
        }
        if ((mouse.buttons & 1) && !(previous_buttons & 1)) {
            unsigned task=y+1==rows ? task_at(x) : WM_COUNT;
            unsigned id=task<WM_COUNT ? task : target_at_pointer();
            if (id < WM_COUNT) {
                /* Latch a press even when release is in the same USB poll. */
                struct q9a_canvas_mouse m = canvas_mouse(id);
                if (task == WM_COUNT && m.inside) {
                    windows[id].press_x = m.x;
                    windows[id].press_y = m.y;
                    windows[id].press_sequence++;
                }
                select_window(id);
                if (layout==CUSTOM && task==WM_COUNT)
                    title_press(id,mouse.x,mouse.y,now);
            }
        } else if (drag < WM_COUNT)
            drag_window(mouse.x, mouse.y);
    }
    sync_pointer();
}
