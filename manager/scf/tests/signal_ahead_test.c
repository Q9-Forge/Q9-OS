/* Interrupt characters work while no process reads, other input is kept in order. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../scf_common/native.c"

static struct state device;
static struct q9a_file_ops ops;
static struct q9a_scf_path_options opt={.pd_optsize=sizeof opt,.pd_eorch=13};
static struct q9a_scf_lu_options unit={.v_optsize=sizeof unit,.v_stopbits=1,.v_wordsize=8,.v_intr=3,.v_quit=5};
static const char *input="";
static unsigned left;
static int get_byte(void *unused) { (void)unused;if(!left) return -246;--left;return (unsigned char)*input++; }
static void put_byte(void *unused,unsigned char c) { (void)unused;(void)c; }
static void type(const char *text,unsigned count) { assert(!left);input=text;left=count; }
static int status(unsigned code) { return ops.getstat(&device,0,code,0,0); }
int main(void)
{
    struct q9a_char_ops driver={.abi=Q9A_IO_ABI,.read=get_byte,.write=put_byte};
    char got[600];static char many[600];
    opt.pd_inmap[12].type=Q9A_MAP_EDIT;opt.pd_inmap[12].func_code=Q9A_EDIT_ENDOREC;
    assert(!q9a_scf_start(&device,sizeof device,&driver,&opt,&unit,&ops) && !ops.open(&device,0,3));
    type("dir\r",4);
    assert(!status(Q9A_SCF_SIGNAL) && status(Q9A_SCF_AHEAD)==4 && !left);
    assert(ops.read(&device,0,got,80,1)==4 && !memcmp(got,"dir\r",4) && !status(Q9A_SCF_AHEAD));
    type("ab\003c",4);
    assert(status(Q9A_SCF_SIGNAL)==Q9A_S_INT && status(Q9A_SCF_AHEAD)==3);
    assert(!status(Q9A_SCF_FLUSH) && !status(Q9A_SCF_AHEAD) && left==1);
    assert(ops.read(&device,0,got,1,0)==1 && got[0]=='c');
    type("\005",1);
    assert(status(Q9A_SCF_SIGNAL)==Q9A_S_QUIT);
    /* Not flushed: the next reader gets it. */
    assert(ops.read(&device,0,got,1,0)==Q9A_IO_QUIT && !status(Q9A_SCF_AHEAD));
    for(unsigned i=0;i<sizeof many;i++) many[i]=(char)('a'+i%26);
    type(many,sizeof many);
    assert(!status(Q9A_SCF_SIGNAL) && status(Q9A_SCF_AHEAD)==TYPE_AHEAD && left==sizeof many-TYPE_AHEAD);
    assert(ops.read(&device,0,got,sizeof many,0)==(int)sizeof many && !memcmp(got,many,sizeof many));
    struct q9a_scf_path_options raw;
    assert(!ops.getstat(&device,0,Q9A_SS_PATHOPT,&raw,sizeof raw));
    raw.pd_intr=raw.pd_quit=0;
    assert(!ops.setstat(&device,0,Q9A_SS_PATHOPT,&raw,sizeof raw));
    type("\003",1);
    assert(!status(Q9A_SCF_SIGNAL) && left==1 && ops.read(&device,0,got,1,0)==1 && got[0]==3);
    puts("PASS interrupt characters without a reader, type-ahead order, overflow and raw paths");
}
