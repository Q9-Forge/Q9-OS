#include <assert.h>
#include <stdio.h>
#include "../hog_input.h"

struct host_fixture { unsigned writes, fail_on; };

static int mock_write(void *context, uint32_t session, uint16_t handle,
                      const uint8_t *value, size_t length, int with_response)
{
    struct host_fixture *fixture = context;
    assert(session == 12 && fixture->writes < 3);
    if (fixture->writes == 0) {
        assert(handle == 19 && length == 1 && value[0] == 0 && !with_response);
    } else {
        assert(handle == (fixture->writes == 1 ? 21 : 31));
        assert(length == 2 && value[0] == 1 && value[1] == 0 && with_response);
    }
    return ++fixture->writes == fixture->fail_on;
}

static void configure_test(struct q9_hid_input *input)
{
    struct q9_hog_peer peer = {0};
    struct q9_hog_characteristics handles = {19, 20, 21, 30, 31};
    for (unsigned fail = 1; fail <= 3; ++fail) {
        struct host_fixture fixture = {.fail_on = fail};
        assert(q9_hog_configure(&peer, input, 12, &handles, mock_write, &fixture) < 0);
        assert(fixture.writes == fail && !peer.input && q9_hid_mouse_event(input) == -1);
    }
    struct host_fixture fixture = {0};
    handles.mouse_cccd = 0;
    assert(q9_hog_configure(&peer, input, 12, &handles, mock_write, &fixture) < 0);
    assert(!fixture.writes);
    handles.mouse_cccd = 31;
    assert(!q9_hog_configure(&peer, input, 12, &handles, mock_write, &fixture));
    assert(fixture.writes == 3 && q9_hid_mouse_event(input) == (INT64_C(1) << 32));
    q9_hog_close(&peer, 12);
    assert(q9_hid_mouse_event(input) == 0);
}

static void keyboard_test(struct q9_hid_input *input)
{
    static const uint8_t press[] = {2, 0, 4, 0, 0, 0, 0, 0};
    static const uint8_t release[8];
    struct q9_hog_peer keyboard = {0};
    assert(q9_hog_notify(&keyboard, 1, 20, press, sizeof(press), 0) == 0);
    assert(q9_hog_open(&keyboard, input, 0, 20, 0) < 0);
    assert(q9_hog_open(&keyboard, input, 1, 20, 20) < 0);
    assert(q9_hog_open(&keyboard, input, 1, 20, 0) == 0);
    assert(q9_hog_open(&keyboard, input, 2, 20, 0) < 0);
    assert(q9_hog_notify(&keyboard, 1, 21, press, sizeof(press), 0) == 0);
    assert(q9_hog_notify(&keyboard, 1, 20, press, sizeof(press) - 1, 0) < 0);
    assert(q9_hog_notify(&keyboard, 1, 20, NULL, sizeof(press), 0) < 0);
    assert(q9_hid_getchar(input) == -1);

    assert(q9_hog_notify(&keyboard, 1, 20, press, sizeof(press), 1) == 1);
    assert(q9_hid_getchar(input) == 'A');
    assert(q9_hog_notify(&keyboard, 1, 20, press, sizeof(press), 2) == 1);
    assert(q9_hid_getchar(input) == -1);
    q9_hog_repeat(&keyboard, 501);
    assert(q9_hid_getchar(input) == 'A');
    assert(q9_hog_notify(&keyboard, 1, 20, release, sizeof(release), 502) == 1);
    q9_hog_repeat(&keyboard, 550);
    assert(q9_hid_getchar(input) == -1);

    assert(q9_hog_notify(&keyboard, 1, 20, press, sizeof(press), 602) == 1);
    assert(q9_hid_getchar(input) == 'A');
    q9_hog_close(&keyboard, 1);
    q9_hog_repeat(&keyboard, 1200);
    assert(q9_hid_getchar(input) == -1);
    assert(q9_hog_open(&keyboard, input, 2, 20, 0) == 0);
    q9_hog_close(&keyboard, 1);
    assert(q9_hog_notify(&keyboard, 1, 20, press, sizeof(press), 1200) == 0);
    assert(q9_hog_notify(&keyboard, 2, 20, press, sizeof(press), 1200) == 1);
    assert(q9_hid_getchar(input) == 'A');
    q9_hog_close(&keyboard, 2);
}

static void mouse_test(struct q9_hid_input *input)
{
    struct q9_hid_mouse wired = {0};
    struct q9_hog_peer mouse = {0};
    static const uint8_t press[] = {2, (uint8_t)-7, 12};
    q9_hid_mouse_attach(input, &wired);
    assert(q9_hid_mouse_event(input) == (INT64_C(1) << 32));
    q9_hid_mouse_report(input, &wired, 1, 0, 0, 0);
    assert(q9_hid_mouse_event(input) == ((INT64_C(1) << 32) | 1));

    assert(q9_hog_open(&mouse, input, 3, 0, 40) == 0);
    assert(q9_hid_mouse_event(input) == ((INT64_C(1) << 32) | 1));
    assert(q9_hog_notify(&mouse, 3, 40, press, 2, 0) < 0);
    assert(q9_hid_mouse_event(input) == -1);
    assert(q9_hog_notify(&mouse, 3, 40, press, sizeof(press), 0) == 1);
    int64_t event = q9_hid_mouse_event(input);
    assert((event & 7) == 3 && (int8_t)(event >> 8) == -7 && (int8_t)(event >> 16) == 12);
    q9_hog_close(&mouse, 3);
    assert(q9_hid_mouse_event(input) == ((INT64_C(1) << 32) | 1));
    q9_hog_close(&mouse, 3);
    assert(q9_hid_mouse_event(input) == -1);
    q9_hid_mouse_detach(input, &wired);
    assert(q9_hid_mouse_event(input) == 0);
}

int main(void)
{
    struct q9_hid_input input = {0};
    configure_test(&input);
    keyboard_test(&input);
    mouse_test(&input);
    puts("PASS BLE boot input: validated notifications, typing, repeat, reconnect, mouse motion and button cleanup");
}
