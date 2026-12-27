/* Ordinary ReadLn with a wait between every two bytes. No shell or editor ABI. */
#include <assert.h>
#include <string.h>
#include "../scf_common/native.c"

static struct state device;
static struct q9a_file_ops ops;
static struct q9a_scf_path_options opt;
static const unsigned char *input;
static unsigned char output[512];
static unsigned emitted;
static int wait;
static int get_byte(void *unused)
{
    (void)unused;
    if (wait) { wait=0; return Q9A_IO_AGAIN; }
    wait=1;
    return *input ? *input++ : Q9A_IO_EOF;
}
static void put_byte(void *unused, unsigned char c)
{
    (void)unused;
    assert(emitted < sizeof output);
    output[emitted++] = c;
}
static void bind_key(unsigned key, unsigned code)
{
    opt.pd_inmap[key-1] = (struct q9a_inmap){Q9A_MAP_EDIT,code,0,0};
}
static void check(const char *keys, const char *expected)
{
    unsigned char result[80];
    int n;
    emitted=0;
    input=(const unsigned char *)keys;
    do {
        n=ops.read(&device,0,result,sizeof result,1);
        if (n==Q9A_IO_AGAIN) {
            unsigned char c;
            assert(ops.read(&device,1,&c,1,0)==Q9A_IO_AGAIN);
        }
    } while (n==Q9A_IO_AGAIN);
    assert(n==(int)strlen(expected) && !memcmp(result,expected,n));
}
int main(void)
{
    struct q9a_char_ops driver={.abi=Q9A_IO_ABI,.read=get_byte,.write=put_byte};
    struct q9a_scf_lu_options unit={.v_optsize=sizeof unit,.v_stopbits=1,.v_wordsize=8};
    opt=(struct q9a_scf_path_options){.pd_optsize=sizeof opt,.pd_eorch=13,.pd_eofch=4,
        .pd_echo=255,.pd_insm=255,.pd_bspch=8,.pd_backsp=255,.pd_delete=255};
    bind_key(1,Q9A_EDIT_MOVEEND); bind_key(2,Q9A_EDIT_MOVELEFT);
    bind_key(4,Q9A_EDIT_ENDOFILE); bind_key(6,Q9A_EDIT_MOVERIGHT);
    bind_key(7,Q9A_EDIT_DELCHRU); bind_key(8,Q9A_EDIT_DELCHRL);
    bind_key(9,Q9A_EDIT_INSRTMODE); bind_key(11,Q9A_EDIT_TRUNCATE);
    bind_key(12,Q9A_EDIT_DELWRDL); bind_key(13,Q9A_EDIT_ENDOREC);
    bind_key(16,Q9A_EDIT_REPRINT); bind_key(18,Q9A_EDIT_DELWRDR);
    bind_key(21,Q9A_EDIT_DELINE); bind_key(26,Q9A_EDIT_MOVEBEG);
    assert(!q9a_scf_start(&device,sizeof device,&driver,&opt,&unit,&ops));
    assert(!ops.open(&device,0,3) && !ops.open(&device,1,3));
    check("ac\002b\r","abc\r");
    check("bc\032a\001d\r","abcd\r");
    check("abc\032\006\007\r","ac\r");
    check("abc\002\010\r","ac\r");
    check("abc\002\013\r","ab\r");
    check("discard\025ok\r","ok\r");
    check("one two  \014three\r","one three\r");
    check("one two\032\022\r"," two\r");
    check("ab\002\020\r","ab\r");
    assert(emitted==6 && !memcmp(output,"ab\b\ra\r",6));
    check("abc\032\tx\r","xbc\r");
    check("abc\032y\r","ybc\r");
    assert(!ops.getstat(&device,0,Q9A_SS_PATHOPT,&opt,sizeof opt) && !opt.pd_insm);
    check("abc\032\tz\r","zabc\r");
    assert(!ops.getstat(&device,0,Q9A_SS_PATHOPT,&opt,sizeof opt) && opt.pd_insm);
    bind_key(17,11);
    assert(ops.setstat(&device,0,Q9A_SS_PATHOPT,&opt,sizeof opt)==-225);
    bind_key(17,13);
    assert(ops.setstat(&device,0,Q9A_SS_PATHOPT,&opt,sizeof opt)==-225);
    bind_key(17,Q9A_EDIT_MOVELEFT);
    opt.pd_echo=0;
    assert(!ops.setstat(&device,0,Q9A_SS_PATHOPT,&opt,sizeof opt));
    check("ac\021b\r","abc\r");
    assert(!emitted);
    int n;
    unsigned char raw;
    input=(const unsigned char *)"\004";
    do n=ops.read(&device,0,&raw,1,1); while (n==Q9A_IO_AGAIN);
    assert(n==0);  /* IOMan maps a zero-byte line to EOF. */
    input=(const unsigned char *)"\021";
    do n=ops.read(&device,0,&raw,1,0); while (n==Q9A_IO_AGAIN);
    assert(n==1 && raw==17 && !emitted);
    return 0;
}
