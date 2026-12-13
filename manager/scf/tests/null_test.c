#include <assert.h>
#include "../scf_common/native.c"
extern int q9_null_start(void *, size_t, const struct q9a_device_config *,
                         struct q9a_char_ops *, const struct q9a_device_environment *);

static int final_byte(void *ctx)
{
    unsigned *remaining = ctx;
    if (!*remaining) return Q9A_IO_EOF;
    --*remaining;
    return 'A';
}

int main(void)
{
    static struct state s;
    struct q9a_char_ops driver;
    struct q9a_file_ops files;
    struct q9a_scf_path_options path = {.pd_optsize = sizeof path, .pd_eorch = 13};
    path.pd_inmap[12].type = Q9A_MAP_EDIT;
    path.pd_inmap[12].func_code = Q9A_EDIT_ENDOREC;
    struct q9a_scf_lu_options unit = {.v_optsize = sizeof unit, .v_stopbits = 1, .v_wordsize = 8};
    assert(!q9_null_start(0, 0, 0, &driver, 0));
    assert(driver.control(driver.state, Q9A_SS_READY) == Q9A_IO_EOF);
    assert(!q9a_scf_start(&s, sizeof s, &driver, &path, &unit, &files));
    assert(!files.open(&s, 0, 3) && !files.open(&s, 1, 3));
    char buf[4];
    assert(files.write(&s, 0, "test", 4, 0) == 4);
    assert(files.read(&s, 0, buf, 4, 1) == Q9A_IO_EOF);
    assert(files.read(&s, 1, buf, 4, 0) == Q9A_IO_EOF);
    unsigned remaining;
    s.driver.state = &remaining;
    s.driver.read = final_byte;
    for (int line = 0; line <= 1; ++line) {
        remaining = 1;
        assert(files.read(&s, 0, buf, 4, line) == 1 && buf[0] == 'A');
        assert(files.read(&s, 1, buf, 4, line) == Q9A_IO_EOF);
    }
    return 0;
}
