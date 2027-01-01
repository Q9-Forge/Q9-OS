#include "../nimble_hid.h"
#include "../nimble_subscribe.h"
#include "host/ble_hs.h"
#include "native_test.h"

static ble_gatt_disc_svc_fn *service_cb;
static ble_gatt_chr_fn *characteristic_cb;
static ble_gatt_dsc_fn *descriptor_cb;
static void *arg;
static int encrypted;
static unsigned completed, failed;
static uint16_t descriptor_value, descriptor_end;

int ble_gap_conn_find(uint16_t connection, struct ble_gap_conn_desc *link)
{
    assert(connection == 0);
    *link = (struct ble_gap_conn_desc){0};
    link->sec_state.encrypted = encrypted;
    link->sec_state.bonded = 1;
    return 0;
}

int ble_uuid_cmp(const ble_uuid_t *a, const ble_uuid_t *b)
{
    return a->type != BLE_UUID_TYPE_16 || b->type != BLE_UUID_TYPE_16 ||
        ((const ble_uuid16_t *)a)->value != ((const ble_uuid16_t *)b)->value;
}

int ble_gattc_disc_svc_by_uuid(uint16_t connection, const ble_uuid_t *uuid,
                              ble_gatt_disc_svc_fn *callback, void *context)
{
    assert(connection == 0 && !ble_uuid_cmp(uuid, BLE_UUID16_DECLARE(0x1812)));
    service_cb = callback;
    arg = context;
    return 0;
}

int ble_gattc_disc_all_chrs(uint16_t connection, uint16_t first, uint16_t last,
                           ble_gatt_chr_fn *callback, void *context)
{
    assert(connection == 0 && first == 1 && last == 20 && context == arg);
    characteristic_cb = callback;
    return 0;
}

int ble_gattc_disc_all_dscs(uint16_t connection, uint16_t first, uint16_t last,
                           ble_gatt_dsc_fn *callback, void *context)
{
    assert(connection == 0 && context == arg);
    descriptor_value = first;
    descriptor_end = last;
    descriptor_cb = callback;
    return 0;
}

static void complete(void *context, uint32_t session, const struct q9_hog_characteristics *handles)
{
    assert(context == &completed && session == 88);
    if (!handles) {
        ++failed;
        return;
    }
    assert(handles->protocol_mode == 3);
    assert(handles->keyboard_value == 5 && handles->keyboard_cccd == 6);
    assert(handles->mouse_value == 9 && handles->mouse_cccd == 10);
    ++completed;
}

static const struct ble_gatt_error ok, done = {.status = BLE_HS_EDONE};

static void service(void)
{
    const struct ble_gatt_svc service = {
        .start_handle = 1, .end_handle = 20, .uuid.u16 = BLE_UUID16_INIT(0x1812)
    };
    assert(!service_cb(0, &ok, &service, arg));
    assert(!service_cb(0, &done, NULL, arg));
}

static void characteristic(uint16_t definition, uint16_t uuid, uint8_t properties)
{
    const struct ble_gatt_chr chr = {
        .def_handle = definition, .val_handle = definition + 1, .properties = properties,
        .uuid.u16 = BLE_UUID16_INIT(uuid)
    };
    assert(!characteristic_cb(0, &ok, &chr, arg));
}

static int descriptor(uint16_t handle)
{
    const struct ble_gatt_dsc dsc = {.handle = handle, .uuid.u16 = BLE_UUID16_INIT(0x2902)};
    return descriptor_cb(0, &ok, descriptor_value, &dsc, arg);
}

static void characteristics(void)
{
    characteristic(2, 0x2a4e, BLE_GATT_CHR_PROP_WRITE_NO_RSP);
    characteristic(4, 0x2a22, BLE_GATT_CHR_PROP_NOTIFY);
    characteristic(8, 0x2a33, BLE_GATT_CHR_PROP_NOTIFY);
    characteristic(12, 0x2a4d, BLE_GATT_CHR_PROP_NOTIFY);
    assert(!characteristic_cb(0, &done, NULL, arg));
    assert(descriptor_value == 5 && descriptor_end == 7);
}

static ble_gatt_attr_fn *write_cb;
static uint16_t written_handle;
static int writes, subscriptions;

int ble_gattc_write_no_rsp_flat(uint16_t connection, uint16_t handle, const void *data, uint16_t size)
{
    assert(connection == 0 && handle == 3 && size == 1 && *(const uint8_t *)data == 0);
    ++writes;
    return 0;
}

int ble_gattc_write_flat(uint16_t connection, uint16_t handle, const void *data, uint16_t size,
                        ble_gatt_attr_fn *callback, void *context)
{
    const uint8_t *bytes = data;
    assert(connection == 0 && size == 2 && bytes[0] == 1 && bytes[1] == 0);
    written_handle = handle;
    write_cb = callback;
    arg = context;
    ++writes;
    return 0;
}

static void confirmed(void *context, uint32_t session, int status)
{
    assert(context == &subscriptions && session == 88);
    subscriptions += status ? -1 : 1;
}

static void check_subscriptions(void)
{
    const struct q9_hog_characteristics handles = {3, 5, 6, 9, 10};
    struct q9_bt_nimble_subscription subscription = {0};
    assert(!q9_bt_nimble_subscribe(&subscription, 0, 88, &handles, confirmed, &subscriptions));
    assert(written_handle == 6 && !subscriptions && writes == 2);
    struct ble_gatt_attr response = {.handle = 6};
    assert(!write_cb(0, &ok, &response, arg));
    assert(written_handle == 10 && !subscriptions && writes == 3);
    response.handle = 10;
    assert(!write_cb(0, &ok, &response, arg));
    assert(subscriptions == 1);
    assert(!q9_bt_nimble_subscribe(&subscription, 0, 88, &handles, confirmed, &subscriptions));
    assert(!write_cb(0, &done, NULL, arg));
    assert(!subscriptions);
}
Q9_TEST_PROGRAM
{
    Q9_TEST_BEGIN;
    struct q9_bt_nimble_hid request = {0};
    assert(q9_bt_nimble_discover_hid(&request, 0, 88, complete, &completed));
    encrypted = 1;
    assert(!q9_bt_nimble_discover_hid(&request, 0, 88, complete, &completed));
    assert(q9_bt_nimble_discover_hid(&request, 0, 88, complete, &completed));
    service();
    characteristics();
    assert(!descriptor(6));
    assert(!descriptor_cb(0, &done, 5, NULL, arg));
    assert(descriptor_value == 9 && descriptor_end == 11);
    assert(!descriptor(10));
    assert(!descriptor_cb(0, &done, 9, NULL, arg));
    assert(completed == 1 && failed == 0);
    assert(!q9_bt_nimble_discover_hid(&request, 0, 88, complete, &completed));
    service();
    characteristics();
    assert(descriptor(10) && failed == 1);
    check_subscriptions();
    Q9_TEST_LOG("PASS NimBLE HID discovery and confirmed subscriptions for bonded input");
    return 0;
}
