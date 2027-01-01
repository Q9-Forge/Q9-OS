/* Local IOMan path for the privileged Bluetooth service worker. */
#include "q9bluetooth.h"
#include "q9errno.h"
#include "q9filejob.h"
#include "hci_path.h"

struct bt_manager {
    struct q9a_driver_instance device;
    unsigned path, readers, writers;
    int running;
    struct q9_bt_hci_path hci;
    uint8_t key[Q9_BT_VAULT_KEY_SIZE];
    uint8_t vault_status;
};

static struct bt_manager instance;

static void release_path(struct bt_manager *manager)
{
    if (manager->running) {
        if (manager->running == Q9_BT_HCI_PROTOCOL) q9_bt_hci_path_stop(&manager->hci);
        else (void)q9a_driver_call(&manager->device, Q9D_CONTROL, Q9_BT_DEVICE_RELEASE, 0);
        manager->running = 0;
    }
    manager->path = 0;
    if (manager->vault_status == Q9_BT_VAULT_LOADED)
        manager->vault_status = Q9_BT_VAULT_WAITING;
}

static int operate(struct bt_manager *manager, const struct q9a_rfm_job *job)
{
    if (job->operation == Q9R_CLOSE_MASK) {
        if (manager->path && (job->value & (1U << (manager->path - 1))))
            release_path(manager);
        manager->readers &= ~job->value;
        manager->writers &= ~job->value;
        return 0;
    }
    if (job->path >= 32) return -Q9_ERR_BPNUM;
    unsigned bit = 1U << job->path;
    if (job->operation == Q9R_OPEN) {
        if (job->owner >> 16) return -Q9_ERR_PERMIT;
        if (!job->name || job->name_size != sizeof(Q9_BT_DEVICE)) return -Q9_ERR_BPNAM;
        static const char device[] = Q9_BT_DEVICE;
        for (unsigned i = 0; i < sizeof(device); ++i)
            if (job->name[i] != device[i]) return -Q9_ERR_BPNAM;
        switch (job->mode) {
        case 1: manager->readers |= bit; break;
        case 2: manager->writers |= bit; break;
        case 3:
            if (manager->path) return -Q9_ERR_DEVBSY;
            manager->path = job->path + 1;
            break;
        default: return -Q9_ERR_BMODE;
        }
        return 0;
    }
    if ((manager->readers | manager->writers) & bit) {
        if (job->operation == Q9R_CLOSE) {
            manager->readers &= ~bit;
            manager->writers &= ~bit;
            return 0;
        }
        if (job->owner >> 16) return -Q9_ERR_PERMIT;
        if ((manager->readers & bit) && job->operation == Q9R_READ && job->data && job->data_size == 1) {
            job->data[0] = manager->vault_status;
            return 1;
        }
        if ((manager->writers & bit) && job->operation == Q9R_WRITE && job->data &&
            job->data_size == Q9_BT_VAULT_KEY_SIZE) {
            if (manager->vault_status != Q9_BT_VAULT_WAITING) return -Q9_ERR_DEVBSY;
            volatile uint8_t *received = job->data;
            for (unsigned i = 0; i < sizeof(manager->key); ++i) {
                manager->key[i] = received[i];
                received[i] = 0;
            }
            manager->vault_status = Q9_BT_VAULT_QUEUED;
            return Q9_BT_VAULT_KEY_SIZE;
        }
        return -Q9_ERR_BMODE;
    }
    if (job->path + 1 != manager->path) return -Q9_ERR_BPNUM;
    if (job->operation == Q9R_CLOSE) {
        release_path(manager);
        return 0;
    }
    if (job->owner >> 16) return -Q9_ERR_PERMIT;
    if (job->operation == Q9R_WRITE) {
        if (manager->running == Q9_BT_HCI_PROTOCOL)
            return q9_bt_hci_path_write(&manager->hci, job->data, job->data_size);
        if (!job->data || job->data_size != 1) return -Q9_ERR_PARAM;
        if (manager->running) return -Q9_ERR_DEVBSY;
        if (job->data[0] == Q9_BT_HCI_PROTOCOL) {
            if (manager->vault_status != Q9_BT_VAULT_LOADED) return -Q9_ERR_NOTRDY;
            int status = q9_bt_hci_path_start(&manager->hci, &manager->device);
            if (status) return status;
            manager->running = Q9_BT_HCI_PROTOCOL;
            return 1;
        }
        if (job->data[0] != Q9_BT_WORKER_PROTOCOL) return -Q9_ERR_PARAM;
        int status = q9a_driver_call(&manager->device, Q9D_CONTROL, Q9_BT_DEVICE_ACQUIRE,
                                     Q9_BT_WORKER_PROTOCOL);
        if (status) return status < 0 ? status : -Q9_ERR_NOTRDY;
        manager->running = 1;
        return 1;
    }
    if (job->operation == Q9R_READ) {
        if (manager->running == Q9_BT_HCI_PROTOCOL)
            return q9_bt_hci_path_read(&manager->hci, job->data, job->data_size);
        if (job->data && job->data_size == Q9_BT_VAULT_KEY_SIZE) {
            if (manager->vault_status != Q9_BT_VAULT_QUEUED) return -Q9_ERR_NOTRDY;
            volatile uint8_t *key = manager->key;
            for (unsigned i = 0; i < sizeof(manager->key); ++i) {
                job->data[i] = key[i];
                key[i] = 0;
            }
            manager->vault_status = Q9_BT_VAULT_LOADED;
            return Q9_BT_VAULT_KEY_SIZE;
        }
        if (!job->data || job->data_size != 1) return -Q9_ERR_PARAM;
        if (!manager->running) return -Q9_ERR_NOTRDY;
        int status = q9a_driver_call(&manager->device, Q9D_CONTROL, Q9_BT_DEVICE_POLL, 0);
        if (status < 0) return status;
        if (status != Q9_BT_DEVICE_IDLE && status != Q9_BT_DEVICE_READY) return -Q9_ERR_BMID;
        job->data[0] = (uint8_t)status;
        return 1;
    }
    return -Q9_ERR_UNKSVC;
}

int64_t q9a_driver_dispatch(void *state, uint64_t op, uintptr_t a, uintptr_t n)
{
    (void)state;
    struct bt_manager *manager = &instance;
    if (op == Q9D_START && a && n == sizeof(struct q9_local_manager_config)) {
        const struct q9_local_manager_config *config = (const void *)a;
        if (config->abi != Q9_LOCAL_MANAGER_ABI || !config->driver.entry)
            return -Q9_ERR_BMID;
        *manager = (struct bt_manager){.device = config->driver};
        return 0;
    }
    if (op == Q9D_FILE_JOB && a && n == sizeof(struct q9a_rfm_job)) {
        struct q9a_rfm_job *job = (void *)a;
        job->result = operate(manager, job);
        job->done = 1;
        return 0;
    }
    return op == Q9D_POLL ? 0 : -Q9_ERR_UNKSVC;
}
