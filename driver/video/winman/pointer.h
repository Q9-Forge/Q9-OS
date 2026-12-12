/* Pointer policy lives here. Only the display backend touches scanout. */
static struct q9a_mouse_state mouse;
static unsigned pointer_cols, pointer_rows, cw, ch, drawn_version, drawn_x, drawn_y;
static unsigned drag = WM_COUNT, grab_x;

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
static void sync_pointer(void)
{
    struct buffer *b = 0;
    if (mouse.connected && pointer_grid()) {
        unsigned id = target_at_pointer();
        mouse.window = id < WM_COUNT ? id + 1 : 0;
        id = owners[visible_y / ch][visible_x / cw];
        b = lookup(id < WM_COUNT ? windows[id].pointer : 0xcc01);
        if (b && b->format != 0x86)
            b = 0;
    }
    unsigned version = b ? b->version : 0;
    if (drawn_version == version && (!version || (drawn_x == visible_x && drawn_y == visible_y)))
        return;
    struct wm_pointer p = {visible_x, visible_y, b ? b->width : 0, b ? b->height : 0,
                           b ? pool + b->offset : 0};
    if (!q9a_driver_call(&devices.output, Q9D_POINTER, (uintptr_t)&p, sizeof p)) {
        drawn_x = p.x;
        drawn_y = p.y;
        drawn_version = version;
    }
}
static void drag_title(unsigned x, unsigned y)
{
    struct rect *box = &windows[drag].box, old = *box;
    box->x = clamp_position((int)x - (int)grab_x, cols - box->w);
    box->y = clamp_position(y, rows - box->h);
    if (intersects_protected(drag, *box))
        *box = old;
    if (box->x == old.x && box->y == old.y)
        return;
    for (unsigned r = 0; r < rows; r++)
        if (r - old.y < old.h || r - box->y < box->h)
            map_row(owners[r], r);
    damage(old.x, old.y, old.w, old.h);
    damage(box->x, box->y, box->w, box->h);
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
                if (layout == CUSTOM && windows[id].box.y == y) {
                    drag = id;
                    grab_x = x - windows[id].box.x;
                }
            }
        } else if (drag < WM_COUNT)
            drag_title(x, y);
    }
    sync_pointer();
}
