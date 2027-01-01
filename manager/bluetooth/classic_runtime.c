#include "classic_runtime.h"
#include "../../driver/bluetooth/usb_port.h"
#include "q9errno.h"

static uint32_t enter(void *context)
{
    const struct q9_bt_classic_runtime *runtime = context;
    return runtime->config.enter(runtime->config.context);
}

static void leave(void *context, uint32_t state)
{
    const struct q9_bt_classic_runtime *runtime = context;
    runtime->config.leave(runtime->config.context, state);
}

static uint32_t time_now(const struct q9_bt_classic_runtime *runtime)
{
    return runtime->config.millis(runtime->config.context);
}

static void wipe(void *memory, size_t size)
{
    volatile uint8_t *bytes = memory;
    while (size--) *bytes++ = 0;
}

static int push(struct q9_classic_packet_queue *queue, const uint8_t *data, size_t size, int acl)
{
    if (!size || size > Q9_BT_HCI_ACL_MAX || queue->count == Q9_CLASSIC_HCI_QUEUE) return -1;
    unsigned tail = (queue->head + queue->count) % Q9_CLASSIC_HCI_QUEUE;
    struct q9_classic_hci_packet *packet = &queue->items[tail];
    packet->size = size;
    packet->acl = acl;
    for (size_t i = 0; i < size; ++i) packet->bytes[i] = data[i];
    ++queue->count;
    return 0;
}

static void pop(struct q9_classic_packet_queue *queue)
{
    wipe(&queue->items[queue->head], sizeof(queue->items[0]));
    queue->head = (queue->head + 1) % Q9_CLASSIC_HCI_QUEUE;
    --queue->count;
}

static int send(void *context, const uint8_t *data, size_t size, int acl)
{
    struct q9_bt_classic_runtime *runtime = context;
    uint32_t state = enter(runtime);
    int result = runtime->status == 1 ? push(&runtime->tx, data, size, acl) : -1;
    leave(runtime, state);
    return result;
}

static int send_command(void *context, const uint8_t *data, size_t size)
{ return send(context, data, size, 0); }

static int send_acl(void *context, const uint8_t *data, size_t size)
{ return send(context, data, size, 1); }

static void receive(void *context, const uint8_t *data, size_t size, int acl)
{
    struct q9_bt_classic_runtime *runtime = context;
    uint32_t state = enter(runtime);
    if (push(&runtime->rx, data, size, acl)) runtime->status = -Q9_ERR_NOTRDY;
    leave(runtime, state);
}

static void receive_event(void *context, const uint8_t *data, size_t size)
{ receive(context, data, size, 0); }

static void receive_acl(void *context, const uint8_t *data, size_t size)
{ receive(context, data, size, 1); }

static int random_pin(void *context, uint32_t *pin)
{
    const struct q9_bt_classic_runtime *runtime = context;
    return runtime->config.random_pin(runtime->config.key_context, pin);
}

static int open_key(void *context, struct q9_bt_bond_crypto *crypto)
{
    const struct q9_bt_classic_runtime *runtime = context;
    return runtime->config.open_key(runtime->config.key_context, crypto);
}

static void close_key(void *context)
{
    const struct q9_bt_classic_runtime *runtime = context;
    runtime->config.close_key(runtime->config.key_context);
}

static int start_host(void *context)
{
    struct q9_bt_classic_runtime *runtime = context;
    uint32_t state = enter(runtime);
    runtime->requested = 1;
    runtime->stopping = 0;
    runtime->deadline = time_now(runtime) + 5000;
    leave(runtime, state);
    return 0;
}

static int poll_host(void *context)
{
    struct q9_bt_classic_runtime *runtime = context;
    uint32_t state = enter(runtime);
    int result = runtime->status;
    leave(runtime, state);
    if (result != 1) {
        if (!result && (int32_t)(time_now(runtime) - runtime->deadline) >= 0) return -Q9_ERR_NOTRDY;
        return result;
    }
    if (!runtime->host.running && q9_classic_hci_start(&runtime->host)) return -Q9_ERR_NOTRDY;
    for (unsigned i = 0; i < Q9_CLASSIC_HCI_QUEUE; ++i) {
        struct q9_classic_hci_packet packet;
        state = enter(runtime);
        if (!runtime->rx.count) {
            leave(runtime, state);
            break;
        }
        packet = runtime->rx.items[runtime->rx.head];
        pop(&runtime->rx);
        leave(runtime, state);
        uint32_t now = time_now(runtime);
        if (packet.acl) q9_classic_hci_acl(&runtime->host, packet.bytes, packet.size, now);
        else q9_classic_hci_event(&runtime->host, packet.bytes, packet.size, now);
        wipe(&packet, sizeof(packet));
    }
    result = q9_classic_hci_ready(&runtime->host);
    if (result < 0 || (!result && (int32_t)(time_now(runtime) - runtime->deadline) >= 0))
        return -Q9_ERR_NOTRDY;
    return result;
}

static int stop_host(void *context)
{
    struct q9_bt_classic_runtime *runtime = context;
    if (!runtime->stopping) {
        runtime->stopping = 1;
        runtime->deadline = time_now(runtime) + 250;
        q9_classic_hci_stop(&runtime->host);
    }
    uint32_t state = enter(runtime);
    if (runtime->requested && runtime->status == 1 && (runtime->in_usb || runtime->tx.count) &&
        (int32_t)(time_now(runtime) - runtime->deadline) < 0) {
        leave(runtime, state);
        return 1;
    }
    runtime->requested = 0;
    int active = runtime->bound || runtime->in_usb;
    leave(runtime, state);
    return active;
}

int q9_bt_classic_runtime_init(struct q9_bt_classic_runtime *runtime,
                              const struct q9_bt_classic_runtime_config *config)
{
    if (!runtime || !config || !config->usb.entry || !config->input || !config->enter ||
        !config->leave || !config->millis || !config->open_key || !config->close_key ||
        !config->random_pin) return -Q9_ERR_PARAM;
    *runtime = (struct q9_bt_classic_runtime){.config = *config};
    volatile struct q9_classic_hci_transport transport_binding = {0};
    transport_binding.context = runtime;
    transport_binding.command = send_command;
    transport_binding.acl = send_acl;
    transport_binding.random_pin = random_pin;
    transport_binding.keyboard = NULL;
    const struct q9_classic_hci_transport transport = transport_binding;
    struct q9_bt_classic_host host;
    if (q9_classic_hci_init(&runtime->host, &runtime->device.classic, &transport, &host))
        return -Q9_ERR_PARAM;
    volatile struct q9_bt_device_platform platform_binding = {0};
    platform_binding.context = runtime;
    platform_binding.journal = config->journal;
    platform_binding.open_key = open_key;
    platform_binding.close_key = close_key;
    platform_binding.start_host = start_host;
    platform_binding.poll_host = poll_host;
    platform_binding.stop_host = stop_host;
    platform_binding.lock = enter;
    platform_binding.unlock = leave;
    const struct q9_bt_device_platform platform = platform_binding;
    return q9_bt_classic_device_init(&runtime->device, &platform, &host, config->input);
}

int q9_bt_classic_runtime_control(struct q9_bt_classic_runtime *runtime, unsigned operation, unsigned argument)
{
    return q9_bt_device_runtime_control(&runtime->device.runtime, operation, argument);
}

void q9_bt_classic_runtime_host_step(struct q9_bt_classic_runtime *runtime)
{
    q9_bt_device_runtime_step(&runtime->device.runtime, time_now(runtime));
}

static int usb_step(struct q9_bt_classic_runtime *runtime)
{
    const struct q9a_driver_instance *usb = &runtime->config.usb;
    if (!runtime->bound) {
        volatile struct q9_bt_usb_hci_sink binding;
        binding.context = runtime;
        binding.event = receive_event;
        binding.acl = receive_acl;
        const struct q9_bt_usb_hci_sink sink = binding;
        if (q9a_driver_call(usb, Q9D_BT_USB_TRANSPORT, Q9_BT_USB_BIND, (uintptr_t)&sink)) return -1;
        runtime->bound = 1;
    }
    struct q9_bt_usb_hci *controller = NULL;
    if (q9a_driver_call(usb, Q9D_BT_USB_TRANSPORT, Q9_BT_USB_QUERY, (uintptr_t)&controller)) return -1;
    if (!controller) {
        if (runtime->lifetime) return -1;
        if (!runtime->activated) {
            int status = (int)q9a_driver_call(usb, Q9D_BT_USB_TRANSPORT, Q9_BT_USB_ACTIVATE_PROXY, 0);
            if (status > 0) runtime->activated = 1;
        }
        return 0;
    }
    if (!controller->lifetime || (runtime->lifetime && runtime->lifetime != controller->lifetime))
        return -1;
    runtime->lifetime = controller->lifetime;
    if (q9_bt_usb_hci_poll(controller)) return -1;
    uint32_t state = enter(runtime);
    struct q9_classic_hci_packet *packet = runtime->tx.count ? &runtime->tx.items[runtime->tx.head] : NULL;
    leave(runtime, state);
    if (!packet) return 1;
    int result = packet->acl ? q9_bt_usb_hci_acl(controller, packet->bytes, packet->size) :
                               q9_bt_usb_hci_command(controller, packet->bytes, packet->size);
    if (result < 0) return -1;
    if (!result) {
        state = enter(runtime);
        pop(&runtime->tx);
        leave(runtime, state);
    }
    return 1;
}

void q9_bt_classic_runtime_usb_step(struct q9_bt_classic_runtime *runtime)
{
    uint32_t state = enter(runtime);
    int requested = runtime->requested;
    int status = runtime->status;
    if (!requested && !runtime->bound) {
        leave(runtime, state);
        return;
    }
    runtime->in_usb = 1;
    leave(runtime, state);
    if (requested) {
        if (status >= 0) status = usb_step(runtime);
    } else {
        (void)q9a_driver_call(&runtime->config.usb, Q9D_BT_USB_TRANSPORT, Q9_BT_USB_UNBIND, 0);
        runtime->bound = runtime->activated = 0;
        runtime->lifetime = 0;
        status = 0;
    }
    state = enter(runtime);
    if (!requested) {
        wipe(&runtime->tx, sizeof(runtime->tx));
        wipe(&runtime->rx, sizeof(runtime->rx));
    }
    if (!requested || runtime->status >= 0)
        runtime->status = status < 0 ? -Q9_ERR_NOTRDY : status;
    runtime->in_usb = 0;
    leave(runtime, state);
}
