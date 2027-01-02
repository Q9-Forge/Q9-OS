/* Execute the real installer against the real FAT manager, with a host console
 * and block transport. This does not emulate SCF or kernel pointer validation. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <programs/user.h>
#include "../../../../../include/q9block_manager.h"
#include "../../../../../include/q9scf_options.h"
extern int64_t q9a_driver_dispatch(void *,uint64_t,uintptr_t,uintptr_t);
extern int q9a_program(const char *);
static unsigned char *image;static size_t image_size;
static unsigned char used[32];
static const char *scenario;
static unsigned write_count;
static int64_t disk(void *state,uint64_t op,uintptr_t a,uintptr_t b)
{
    (void)state;(void)b;
    if(op==Q9D_BLOCK_INFO) { *(struct q9a_block_info *)a=(struct q9a_block_info){image_size/512,512,0};return 0; }
    if(op==Q9D_BLOCK_SYNC) return 0;
    struct q9a_block_read *r=(void *)a;
    assert(r->sector<image_size/512);
    if(op==Q9D_BLOCK_READ) {memcpy(r->buffer,image+r->sector*512,512);return 0;}
    assert(op==Q9D_BLOCK_WRITE && r->sector>=2048 && r->sector<2048+131072);
    if(!strcmp(scenario,"disk-error") && ++write_count>=3) return -1;
    memcpy(image+r->sector*512,r->buffer,512);return 0;
}
static struct result result(int64_t n) { return (struct result){n,0}; }
void put(const char *s) { fputs(s,stderr); }
/* One FAT volume stands for both disks. Boot files must use the boot volume, all others /dd. */
static uint64_t on_disk(uint64_t a)
{
    static char path[256];
    const char *name=(void *)(uintptr_t)a;
    int boot=!strncmp(name,Q9_BOOT_VOLUME,sizeof(Q9_BOOT_VOLUME)-1);
    assert(boot || !strncmp(name,"/dd",3));
    const char *rest=name+(boot?sizeof(Q9_BOOT_VOLUME)-1:3);
    if(*rest) assert(boot==(!strncmp(rest,"/q9boot",7) || !strncmp(rest,"/q9pi400.img",12)));
    snprintf(path,sizeof path,"/dd%s",rest);
    return (uintptr_t)path;
}
struct result call4(unsigned op,uint64_t a,uint64_t b,uint64_t c,uint64_t d)
{
    if(op==Q9A_SRQMEM) return (struct result){(int64_t)(uintptr_t)calloc(1,a),a};
    if(op==Q9A_SRTMEM) {free((void *)(uintptr_t)a);return result(0);}
    if(op==Q9A_POWER) return result(0);
    if(op==Q9A_I_OPEN && !strcmp((void *)(uintptr_t)a,"/t0"))
        return result(!strcmp(scenario,"unchanged")?-216:100);
    if(op==Q9A_I_OPEN && !strcmp((void *)(uintptr_t)a,"/term")) {
        assert(!strcmp(scenario,"unchanged"));
        return result(100);
    }
    if(a==100) {
        if(op==Q9A_I_CLOSE) return result(0);
        if(op==Q9A_I_GETSTT) {memset((void *)(uintptr_t)c,0,d);return result(0);}
        if(op==Q9A_I_SETSTT) return result(0);
        if(op==Q9A_I_WRITE) {size_t n=fwrite((void *)(uintptr_t)b,1,c,stdout);fflush(stdout);return result(n);}
        assert(op==Q9A_I_READLN);
        char *out=(void *)(uintptr_t)b;size_t n=0;
        while(n<c) {int ch=getchar();if(ch==EOF) return result(-211);out[n++]=(char)ch;if(ch==13) break;}
        return result(n);
    }
    if(op==Q9A_I_OPEN || op==Q9A_I_CREATE || op==Q9A_I_MAKDIR || op==Q9A_I_DELETE) a=on_disk(a);
    struct q9a_rfm_job j={0};
    if(op==Q9A_I_OPEN || op==Q9A_I_CREATE) {
        unsigned id;for(id=0;id<32 && used[id];id++) {}assert(id<32);
        j.operation=Q9R_OPEN;j.path=id;j.name=(void *)(uintptr_t)a;j.mode=b|(op==Q9A_I_CREATE?0x100:0);j.permissions=c;
        q9a_driver_dispatch(0,Q9D_FILE_JOB,(uintptr_t)&j,sizeof(j));
        if(!j.result) used[id]=1;return result(j.result?j.result:id);
    }
    j.path=a;
    if(op==Q9A_I_CLOSE) {j.operation=Q9R_CLOSE;used[a]=0;}
    else if(op==Q9A_I_MAKDIR) {j.operation=Q9R_MKDIR;j.name=(void *)(uintptr_t)a;j.mode=b;}
    else if(op==Q9A_I_DELETE) {j.operation=Q9R_REMOVE;j.name=(void *)(uintptr_t)a;j.mode=b;}
    else if(op==Q9A_I_READ || op==Q9A_I_WRITE) {
        j.operation=op==Q9A_I_READ?Q9R_READ:Q9R_WRITE;j.data=(void *)(uintptr_t)b;j.count=j.data_size=c;
    } else if(op==Q9A_I_GETSTT) {j.operation=Q9R_STATUS;j.argument=b;}
    else if(op==Q9A_I_SETSTT) {
        assert(b==Q9A_SS_RENAME);j.operation=Q9R_SETSTAT;j.argument=b;j.data=(void *)(uintptr_t)c;j.count=j.data_size=d;
        if(!strcmp(scenario,"commit-error") && !strcmp(((struct q9a_rename *)j.data)->old_name,"q9boot.new")) return result(-244);
    } else {assert(0);}
    q9a_driver_dispatch(0,Q9D_FILE_JOB,(uintptr_t)&j,sizeof(j));
    if(!j.result && op==Q9A_I_GETSTT) return result(j.value);
    return result(j.result);
}
int main(int argc,char **argv)
{
    assert(argc==3);scenario=argv[2];FILE *f=fopen(argv[1],"rb");assert(f);
    fseek(f,0,SEEK_END);image_size=ftell(f);rewind(f);image=malloc(image_size);
    assert(fread(image,1,image_size,f)==image_size);fclose(f);
    struct q9_block_manager_config config={.abi=Q9_BLOCK_MANAGER_ABI,.partition=1,.mode=3,.device="/dd",.block={0,disk}};
    assert(!q9a_driver_dispatch(0,Q9D_START,(uintptr_t)&config,sizeof(config)));
    int code=q9a_program("");
    f=fopen(argv[1],"wb");assert(f && fwrite(image,1,image_size,f)==image_size);fclose(f);free(image);
    return code;
}
