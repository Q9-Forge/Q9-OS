/* QEMU-only platform. Exercise the real device lifecycle over shared IOMan
 * without a radio, physical keystore, or asynchronous hardware worker. */
#include "../nimble_device.h"
static struct q9_bt_nimble_device device;
#include "bond_fixture.h"
#include "q9driver.h"
#include "q9errno.h"

static struct q9_hid_input input;
static unsigned ticks, polls;

static int open_key(void *context, struct q9_bt_bond_crypto *crypto)
{
    (void)context;
    *crypto = (struct q9_bt_bond_crypto){NULL, fixture_seal, fixture_unseal};
    return 0;
}
static void close_key(void *context) { (void)context; }

static int read_slot(void *context, unsigned slot, uint8_t *buffer, size_t capacity)
{
    (void)context; (void)slot; (void)buffer; (void)capacity;
    return 0;
}
static int write_slot(void *context, unsigned slot, const uint8_t *buffer, size_t length)
{
    (void)context; (void)slot; (void)buffer; (void)length;
    return -1;
}
static int remove_slot(void *context, unsigned slot)
{
    (void)context; (void)slot;
    return -1;
}

static int start_host(void *context) { (void)context; polls = 0; return 0; }
static int poll_host(void *context)
{
    (void)context;
    if (++polls == 1) return 0;
    return polls <= 4 ? 1 : -Q9_ERR_NOTRDY;
}
static int stop_host(void *context) { (void)context; return 0; }
static uint32_t lock(void *context) { (void)context; return 0; }
static void unlock(void *context, uint32_t state) { (void)context; (void)state; }

static int passkey(void *context, uint32_t *value) { (void)context; (void)value; return -1; }
int q9_bt_nimble_worker_start(struct q9_bt_nimble_worker *worker, struct q9_hid_input *queue,
                              struct q9_bt_bonds *store, uint8_t address_type,
                              int (*random_passkey)(void *, uint32_t *), void *context, uint32_t now)
{
    (void)worker; (void)queue; (void)store; (void)address_type;
    (void)random_passkey; (void)context; (void)now;
    return 0;
}
int q9_bt_nimble_worker_poll(struct q9_bt_nimble_worker *worker, uint32_t now)
{ (void)worker; (void)now; return 0; }
void q9_bt_stop(struct q9_bt_service *service) { (void)service; }

int64_t q9a_driver_dispatch(void *state, uint64_t operation, uintptr_t request, uintptr_t arg)
{
    (void)state;
    if (operation == Q9D_START) {
        /* Private driver modules are relocated as a unit. Load function
         * and data addresses from the running module. */
        volatile struct q9_bt_nimble_platform binding = {0};
        binding.input = &input;
        binding.passkey = passkey;
        binding.journal.read = read_slot;
        binding.journal.write = write_slot;
        binding.journal.remove = remove_slot;
        binding.open_key = open_key;
        binding.close_key = close_key;
        binding.start_host = start_host;
        binding.poll_host = poll_host;
        binding.stop_host = stop_host;
        binding.lock = lock;
        binding.unlock = unlock;
        const struct q9_bt_nimble_platform platform = binding;
        return q9_bt_nimble_device_init(&device, &platform);
    }
    if (operation != Q9D_CONTROL) return -Q9_ERR_UNKSVC;
    int result = q9_bt_device_runtime_control(&device.runtime, request, arg);
    q9_bt_device_runtime_step(&device.runtime, ++ticks);
    return result;
}
