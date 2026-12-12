/* Pointer policy lives here. Only the display backend touches scanout. */
static struct q9a_mouse_state mouse;
static unsigned pointer_cols, pointer_rows, cw, ch, drawn_version, drawn_x, drawn_y;
static unsigned drag = WM_COUNT, grab_x, resizing;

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
static unsigned target_at_pointer(void)
{
    return owners[mouse.y / ch][mouse.x / cw];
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
    unsigned x = mouse.x - (w->box.x+pad)*cw - (bw-vw)/2;
    unsigned y = mouse.y - (w->box.y+pad)*ch - (bh-vh)/2;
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
    struct rect b=windows[id].box;
    unsigned edge=x==b.x ? LEFT_EDGE : x+1==b.x+b.w ? RIGHT_EDGE : 0;
    if (y+1==b.y+b.h) edge|=BOTTOM_EDGE;
    /* The top four pixels resize. The rest of the title bar moves. */
    if (y==b.y && (edge || (mouse.y%ch<4 && !button(id,x-b.x)))) edge|=TOP_EDGE;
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
        id = owners[visible_y / ch][visible_x / cw];
        b = lookup(id < WM_COUNT ? windows[id].pointer : 0xcc01);
        if (b && b->format != 0x86)
            b = 0;
        unsigned edge=drag < WM_COUNT ? resizing : resize_corner(id, x / cw, y / ch);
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
static void drag_window(unsigned x, unsigned y)
{
    struct window *w = &windows[drag];
    struct rect old = w->box, next = old;
    if (resizing) {
        /* Leave explicit working areas and saved overlays intact. */
        if (w->depth)
            return;
        unsigned min_w = w->area.x + w->area.w + 2;
        unsigned min_h = w->area.y + w->area.h + 2;
        if (min_w < 4) min_w = 4;
        if (min_h < 3) min_h = 3;
        if (resizing&LEFT_EDGE) {
            unsigned end=old.x+old.w;
            next.x=x+min_w>end ? end-min_w : x;
            next.w=end-next.x;
        }
        if (resizing&TOP_EDGE) {
            unsigned end=old.y+old.h;
            next.y=y+min_h>end ? end-min_h : y;
            next.h=end-next.y;
        }
        if (resizing&RIGHT_EDGE) next.w = x + 1 < old.x + min_w ? min_w : x + 1 - old.x;
        if (resizing&BOTTOM_EDGE) next.h = y + 1 < old.y + min_h ? min_h : y + 1 - old.y;
    } else {
        next.x = clamp_position((int)x - (int)grab_x, cols - old.w);
        next.y = clamp_position(y, rows - old.h);
    }
    if ((next.x == old.x && next.y == old.y && next.w == old.w && next.h == old.h) ||
        intersects_protected(drag, next))
        return;
    w->box = next;
    if (resizing) {
        /* Clip the view without scrolling the backing text on each motion. */
        if (w->col >= width(w)) w->col = width(w) - 1;
        if (w->row >= height(w)) w->row = height(w) - 1;
    }
    for (unsigned r = 0; r < rows; r++)
        if (r - old.y < old.h || r - next.y < next.h)
            map_row(owners[r], r);
    if (resizing && next.x==old.x && next.y==old.y)
        damage(old.x, old.y, old.w > next.w ? old.w : next.w, old.h > next.h ? old.h : next.h);
    else {
        damage(old.x, old.y, old.w, old.h);
        damage(next.x, next.y, next.w, next.h);
    }
}
static uint64_t last_click;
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
    unsigned control=y==w->box.y ? button(id,x-w->box.x) : 0;
    if (control) {
        last_click=0;
        title_control(id,control);
        return;
    }
    resizing=resize_corner(id,x,y);
    if (resizing) {
        last_click=0;
        drag=id;
    } else if (y==w->box.y) {
        if (now && last_click && now-last_click<400 && id==click_id && x==click_x && y==click_y) {
            last_click=0;
            struct rect b=w->maximized?w->normal:(struct rect){0,0,cols,rows};
            if (w->depth || intersects_protected(id,b)) return;
            if (!w->maximized) w->normal=w->box;
            w->maximized=!w->maximized;
            place(w,b);
            redraw();
            return;
        }
        last_click=now; click_id=id; click_x=x; click_y=y;
        if (!w->maximized) { drag=id; grab_x=x-w->box.x; }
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
        if (!(mouse.buttons & 1) || layout != CUSTOM || focus != drag)
            drag = WM_COUNT;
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
                    title_press(id,x,y,now);
            }
        } else if (drag < WM_COUNT)
            drag_window(x, y);
    }
    sync_pointer();
}
