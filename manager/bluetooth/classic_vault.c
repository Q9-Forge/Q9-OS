#include "classic_vault.h"
#include "q9errno.h"

static int random_pin(void *context, uint32_t *pin)
{
    const struct q9_bt_wolf_key_session *session = context;
    const uint32_t limit = UINT32_MAX - UINT32_MAX % 1000000U;
    if (!session->active) return -1;
    for (unsigned n = 0; n < 8; ++n) {
        uint32_t random;
        if (wc_RNG_GenerateBlock(session->provider.rng, (uint8_t *)&random, sizeof(random))) return -1;
        if (random < limit) {
            *pin = random % 1000000U;
            return 0;
        }
    }
    return -1;
}

int q9_bt_classic_vault_init(struct q9_bt_classic_runtime *runtime,
                             struct q9_bt_wolf_key_session *session,
                             const struct q9_bt_classic_runtime_config *config)
{
    if (!config || !session || !session->load || !session->provider.rng || session->active)
        return -Q9_ERR_PARAM;
    volatile struct q9_bt_classic_runtime_config binding = *config;
    binding.key_context = session;
    binding.open_key = q9_bt_wolf_key_open;
    binding.close_key = q9_bt_wolf_key_close;
    binding.random_pin = random_pin;
    const struct q9_bt_classic_runtime_config protected_config = binding;
    return q9_bt_classic_runtime_init(runtime, &protected_config);
}
