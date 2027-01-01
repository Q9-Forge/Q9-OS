#include "nimble_hid.h"
#include "host/ble_hs.h"

enum { HID = 0x1812, PROTOCOL = 0x2a4e, BOOT_KEYBOARD = 0x2a22, BOOT_MOUSE = 0x2a33, CCCD = 0x2902 };

static int finish(struct q9_bt_nimble_hid *request, int ok)
{
    q9_bt_nimble_hid_done done = request->done;
    request->done = NULL;
    done(request->context, request->session, ok ? &request->handles : NULL);
    return ok ? 0 : BLE_HS_EBADDATA;
}

static int scan_descriptor(struct q9_bt_nimble_hid *);

static int next_descriptor(uint16_t connection, const struct ble_gatt_error *error,
                           uint16_t value, const struct ble_gatt_dsc *descriptor, void *context)
{
    struct q9_bt_nimble_hid *request = context;
    int mouse = request->descriptor == 1;
    uint16_t expected = mouse ? request->handles.mouse_value : request->handles.keyboard_value;
    uint16_t *cccd = mouse ? &request->handles.mouse_cccd : &request->handles.keyboard_cccd;
    if (connection != request->connection || value != expected) return finish(request, 0);
    if (!error->status) {
        if (!descriptor || descriptor->handle <= value || descriptor->handle > request->end[mouse])
            return finish(request, 0);
        if (!ble_uuid_cmp(&descriptor->uuid.u, BLE_UUID16_DECLARE(CCCD))) {
            if (*cccd) return finish(request, 0);
            *cccd = descriptor->handle;
        }
        return 0;
    }
    if (error->status != BLE_HS_EDONE || !*cccd) return finish(request, 0);
    ++request->descriptor;
    return scan_descriptor(request);
}

static int scan_descriptor(struct q9_bt_nimble_hid *request)
{
    const uint16_t values[] = {request->handles.keyboard_value, request->handles.mouse_value};
    while (request->descriptor < 2 && !values[request->descriptor]) ++request->descriptor;
    if (request->descriptor == 2) return finish(request, 1);
    const unsigned index = request->descriptor;
    if (request->end[index] <= values[index] ||
        ble_gattc_disc_all_dscs(request->connection, values[index], request->end[index],
                               next_descriptor, request)) return finish(request, 0);
    return 0;
}

static void close_previous(struct q9_bt_nimble_hid *request, uint16_t end)
{
    if (request->previous && request->previous == request->handles.keyboard_value) request->end[0] = end;
    if (request->previous && request->previous == request->handles.mouse_value) request->end[1] = end;
}

static int next_characteristic(uint16_t connection, const struct ble_gatt_error *error,
                               const struct ble_gatt_chr *chr, void *context)
{
    struct q9_bt_nimble_hid *request = context;
    if (connection != request->connection) return finish(request, 0);
    if (error->status == BLE_HS_EDONE) {
        close_previous(request, request->last);
        if (!request->handles.protocol_mode ||
            (!request->handles.keyboard_value && !request->handles.mouse_value)) return finish(request, 0);
        return scan_descriptor(request);
    }
    if (error->status || !chr || chr->def_handle <= request->first ||
        chr->def_handle <= request->previous || chr->val_handle <= chr->def_handle ||
        chr->val_handle > request->last) return finish(request, 0);
    close_previous(request, chr->def_handle - 1);
    request->previous = chr->val_handle;
    uint16_t *value;
    unsigned required;
    if (!ble_uuid_cmp(&chr->uuid.u, BLE_UUID16_DECLARE(PROTOCOL))) {
        value = &request->handles.protocol_mode;
        required = BLE_GATT_CHR_PROP_WRITE_NO_RSP;
    } else if (!ble_uuid_cmp(&chr->uuid.u, BLE_UUID16_DECLARE(BOOT_KEYBOARD))) {
        value = &request->handles.keyboard_value;
        required = BLE_GATT_CHR_PROP_NOTIFY;
    } else if (!ble_uuid_cmp(&chr->uuid.u, BLE_UUID16_DECLARE(BOOT_MOUSE))) {
        value = &request->handles.mouse_value;
        required = BLE_GATT_CHR_PROP_NOTIFY;
    } else return 0;
    if (*value || !(chr->properties & required)) return finish(request, 0);
    *value = chr->val_handle;
    return 0;
}

static int next_service(uint16_t connection, const struct ble_gatt_error *error,
                        const struct ble_gatt_svc *service, void *context)
{
    struct q9_bt_nimble_hid *request = context;
    if (connection != request->connection) return finish(request, 0);
    if (error->status == BLE_HS_EDONE) {
        if (!request->first ||
            ble_gattc_disc_all_chrs(connection, request->first, request->last,
                                   next_characteristic, request)) return finish(request, 0);
        return 0;
    }
    if (error->status || !service || request->first || !service->start_handle ||
        service->start_handle >= service->end_handle) return finish(request, 0);
    request->first = service->start_handle;
    request->last = service->end_handle;
    return 0;
}

int q9_bt_nimble_discover_hid(struct q9_bt_nimble_hid *request, uint16_t connection, uint32_t session,
                              q9_bt_nimble_hid_done done, void *context)
{
    if (!request || request->done || !done || !session) return -1;
    struct ble_gap_conn_desc link;
    if (ble_gap_conn_find(connection, &link) || !link.sec_state.encrypted || !link.sec_state.bonded)
        return -1;
    *request = (struct q9_bt_nimble_hid){
        .done = done, .context = context, .session = session, .connection = connection
    };
    if (!ble_gattc_disc_svc_by_uuid(connection, BLE_UUID16_DECLARE(HID), next_service, request))
        return 0;
    request->done = NULL;
    return -1;
}
