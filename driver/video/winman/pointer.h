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
static int resize_corner(unsigned id, unsigned x, unsigned y)
{
    if (layout != CUSTOM || id >= WM_COUNT || windows[id].depth)
        return 0;
    struct rect b = windows[id].box;
    return x + 1 == b.x + b.w && y + 1 == b.y + b.h;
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
        if (b && (drag < WM_COUNT ? resizing : resize_corner(id, x / cw, y / ch))) {
            struct buffer *cursor = lookup(0xcc02);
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
                           b ? pool + b->offset : 0};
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
        next.w = x + 1 < old.x + min_w ? min_w : x + 1 - old.x;
        next.h = y + 1 < old.y + min_h ? min_h : y + 1 - old.y;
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
    if (resizing)
        damage(old.x, old.y, old.w > next.w ? old.w : next.w, old.h > next.h ? old.h : next.h);
    else {
        damage(old.x, old.y, old.w, old.h);
        damage(next.x, next.y, next.w, next.h);
    }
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
            unsigned id = target_at_pointer();
            if (id < WM_COUNT) {
                select_window(id);
                resizing = resize_corner(id, x, y);
                if (layout == CUSTOM && (resizing || windows[id].box.y == y)) {
                    drag = id;
                    grab_x = x - windows[id].box.x;
                }
            }
        } else if (drag < WM_COUNT)
            drag_window(x, y);
    }
    sync_pointer();
}
