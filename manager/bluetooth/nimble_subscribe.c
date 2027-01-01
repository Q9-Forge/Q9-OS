#include "nimble_subscribe.h"
#include "host/ble_hs.h"

static int write_next(struct q9_bt_nimble_subscription *);

static int finish(struct q9_bt_nimble_subscription *request, int status)
{
    q9_bt_nimble_subscribed done = request->done;
    request->done = NULL;
    done(request->context, request->session, status);
    return 0;
}

static int written(uint16_t connection, const struct ble_gatt_error *error,
                   struct ble_gatt_attr *attribute, void *context)
{
    struct q9_bt_nimble_subscription *request = context;
    if (connection != request->connection || error->status || !attribute ||
        attribute->handle != request->handles[request->index]) return finish(request, -1);
    ++request->index;
    if (write_next(request)) return finish(request, -1);
    return 0;
}

static int write_next(struct q9_bt_nimble_subscription *request)
{
    static const uint8_t notify[] = {1, 0};
    while (request->index < 2 && !request->handles[request->index]) ++request->index;
    if (request->index == 2) return finish(request, 0);
    return ble_gattc_write_flat(request->connection, request->handles[request->index],
                               notify, sizeof(notify), written, request);
}

int q9_bt_nimble_subscribe(struct q9_bt_nimble_subscription *request, uint16_t connection,
                           uint32_t session, const struct q9_hog_characteristics *handles,
                           q9_bt_nimble_subscribed done, void *context)
{
    if (!request || request->done || !session || !done || !q9_hog_handles_valid(handles)) return -1;
    struct ble_gap_conn_desc link;
    if (ble_gap_conn_find(connection, &link) || !link.sec_state.encrypted || !link.sec_state.bonded)
        return -1;
    static const uint8_t boot_protocol = 0;
    if (ble_gattc_write_no_rsp_flat(connection, handles->protocol_mode, &boot_protocol, 1)) return -1;
    *request = (struct q9_bt_nimble_subscription){
        .done = done, .context = context, .session = session, .connection = connection,
        .handles = {handles->keyboard_cccd, handles->mouse_cccd}
    };
    if (!write_next(request)) return 0;
    request->done = NULL;
    return -1;
}
