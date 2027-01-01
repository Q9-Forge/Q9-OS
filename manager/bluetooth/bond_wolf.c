#include "bond_wolf.h"
#include <wolfssl/wolfcrypt/aes.h>

enum { NONCE_SIZE = 12, TAG_SIZE = 16, OVERHEAD = NONCE_SIZE + TAG_SIZE };
static const uint8_t domain[] = "Q9 BLE bond storage v1";

static int seal(void *context, const uint8_t *plain, size_t size, uint8_t *out, size_t capacity)
{
    struct q9_bt_bond_wolf *provider = context;
    if (!provider->key || capacity < OVERHEAD || size > capacity - OVERHEAD ||
        size > Q9_BT_BOND_IMAGE - OVERHEAD ||
        wc_RNG_GenerateBlock(provider->rng, out, NONCE_SIZE)) return -1;
    Aes aes;
    if (wc_AesInit(&aes, NULL, INVALID_DEVID)) return -1;
    int status = wc_AesGcmSetKey(&aes, provider->key, 32);
    if (!status)
        status = wc_AesGcmEncrypt(&aes, out + OVERHEAD, plain, (word32)size, out, NONCE_SIZE,
                                  out + NONCE_SIZE, TAG_SIZE, domain, sizeof(domain) - 1);
    wc_AesFree(&aes);
    return status ? -1 : (int)size + OVERHEAD;
}

static int unseal(void *context, const uint8_t *in, size_t size, uint8_t *out, size_t capacity)
{
    const struct q9_bt_bond_wolf *provider = context;
    if (!provider->key || size < OVERHEAD || size > Q9_BT_BOND_IMAGE || size - OVERHEAD > capacity) return -1;
    size -= OVERHEAD;
    Aes aes;
    if (wc_AesInit(&aes, NULL, INVALID_DEVID)) return -1;
    int status = wc_AesGcmSetKey(&aes, provider->key, 32);
    if (!status)
        status = wc_AesGcmDecrypt(&aes, out, in + OVERHEAD, (word32)size, in, NONCE_SIZE,
                                  in + NONCE_SIZE, TAG_SIZE, domain, sizeof(domain) - 1);
    wc_AesFree(&aes);
    if (status) {
        volatile uint8_t *bytes = out;
        for (size_t i = 0; i < size; ++i) bytes[i] = 0;
        return -1;
    }
    return (int)size;
}

int q9_bt_bond_wolf_crypto(struct q9_bt_bond_crypto *crypto, struct q9_bt_bond_wolf *provider)
{
    if (!crypto || !provider || !provider->key || !provider->rng) return -1;
    *crypto = (struct q9_bt_bond_crypto){provider, seal, unseal};
    return 0;
}

void q9_bt_wolf_key_close(void *context)
{
    struct q9_bt_wolf_key_session *session = context;
    volatile uint8_t *bytes = session->key;
    for (size_t i = 0; i < sizeof(session->key); ++i) bytes[i] = 0;
    session->provider.key = NULL;
    session->active = 0;
}

int q9_bt_wolf_key_open(void *context, struct q9_bt_bond_crypto *crypto)
{
    struct q9_bt_wolf_key_session *session = context;
    if (!session || !crypto || session->active) return -1;
    q9_bt_wolf_key_close(session);
    if (!session->provider.rng || !session->load || session->load(session->context, session->key)) {
        q9_bt_wolf_key_close(session);
        return -1;
    }
    session->provider.key = session->key;
    if (q9_bt_bond_wolf_crypto(crypto, &session->provider)) {
        q9_bt_wolf_key_close(session);
        return -1;
    }
    session->active = 1;
    return 0;
}

void q9_bt_bond_vault_close(struct q9_bt_bond_vault *vault)
{
    q9_bt_bonds_close(&vault->store);
    q9_bt_wolf_key_close(&vault->session);
    vault->session = (struct q9_bt_wolf_key_session){0};
}

int q9_bt_bond_vault_open(struct q9_bt_bond_vault *vault, const struct q9_bt_bond_io *io,
                         WC_RNG *rng, q9_bt_bond_key_load load, void *context)
{
    if (!vault) return -1;
    q9_bt_bond_vault_close(vault);
    vault->session = (struct q9_bt_wolf_key_session){
        .load = load, .context = context, .provider = {.rng = rng}
    };
    struct q9_bt_bond_crypto crypto;
    if (!q9_bt_wolf_key_open(&vault->session, &crypto) &&
        !q9_bt_bonds_open(&vault->store, io, &crypto)) return 0;
    q9_bt_bond_vault_close(vault);
    return -1;
}
