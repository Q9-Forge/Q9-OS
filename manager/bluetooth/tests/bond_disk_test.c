#include "../bond_files.h"
#include "bond_fixture.h"
#include "q9rt.h"

int q9a_program(const char *args)
{
    static struct q9_bt_bonds store;
    struct q9_bt_bond_io io;
    struct q9_bt_bond_files files = {{"/dd/SYS/btqatest.0", "/dd/SYS/btqatest.1"}};
    const struct q9_bt_bond_crypto crypto = {NULL, fixture_seal, fixture_unseal};
    const struct q9_bt_bond sample = {
        .identity = {0, {1, 2, 3, 4, 5, 6}}, .authenticated = 1, .length = 1, .data = {42}
    };
    q9_bt_bond_files_io(&io, &files);
    if (!*args || q9_bt_bonds_open(&store, &io, &crypto)) return Q9_ERR_BMID;
    int status = Q9_ERR_BMID;
    const struct q9_bt_bond *entry = q9_bt_bonds_find(&store, &sample.identity);
    while (*args == ' ') ++args;
    switch (*args) {
    case 'w':
        if (!entry && !q9_bt_bonds_put(&store, &sample)) {
            q9_putln(1, "PASS stored synthetic bond on Q9 FAT");
            status = 0;
        }
        break;
    case 'u':
        if (entry && !q9_bt_bonds_put(&store, &sample) &&
            !q9_bt_bonds_put(&store, &sample)) {
            q9_putln(1, "PASS rotated both FAT bond slots");
            status = 0;
        }
        break;
    case 'r':
        if (entry && entry->authenticated && entry->length == 1 && entry->data[0] == 42) {
            q9_putln(1, "PASS reloaded synthetic bond after reboot");
            status = 0;
        }
        break;
    case 'f':
        if (entry && !q9_bt_bonds_forget(&store, &sample.identity)) {
            q9_putln(1, "PASS removed saved bond");
            status = 0;
        }
        break;
    case 'c':
        if (!entry && !store.count) {
            q9_putln(1, "PASS forgotten bond remains absent after reboot");
            status = 0;
        }
        break;
    }
    q9_bt_bonds_close(&store);
    return status;
}
