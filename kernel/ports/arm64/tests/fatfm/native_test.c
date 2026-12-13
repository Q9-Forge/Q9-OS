/* Run the actual packaged file manager through IOMan on AArch64/EL1. */
#include "abi.h"
#include "io.h"
#include "drivers/profile.h"
#include "module_format.h"
#include "descriptor.h"
extern unsigned char disk_image[],disk_end[],fat_module[],fat_end[],dd_module[],dd_end[];
extern unsigned char alias[],alias_end[],second[],second_end[];
extern int q9a_ioman_start(void *,size_t,const struct q9a_io_dependencies *,struct q9a_io_ops *);
static unsigned char fm_data[2][32768] __attribute__((aligned(4096)));
static unsigned char io_data[Q9A_IO_STATE_SIZE] __attribute__((aligned(16)));
static unsigned char heap[65536] __attribute__((aligned(16)));
static size_t heap_used;
static unsigned managers,driver_starts,rejected,released;
static struct q9a_io_ops io;
static Q9X_ModuleInfo fat_info,dd_info;
static void *allocate(size_t size)
{
    size=(size+15)&~(size_t)15;
    if(size>sizeof(heap)-heap_used) return 0;
    void *p=heap+heap_used;heap_used+=size;return p;
}
static void release(void *p,size_t size) { if(p==&rejected && size==sizeof(rejected)) ++released; }
static int equal(const char *a,const char *b) { while(*a && *a==*b) { a++;b++; }return *a==*b; }
static int64_t block(void *ctx,uint64_t op,uintptr_t a,uintptr_t b)
{
    (void)ctx;(void)b;
    if(op==Q9D_START) ++driver_starts;
    if(op==Q9D_START || op==Q9D_STOP) return 0;
    if(op==Q9D_BLOCK_INFO) { *(struct q9a_block_info *)a=(struct q9a_block_info){(disk_end-disk_image)/512,512,0};return 0; }
    if(op==Q9D_BLOCK_SYNC) return 0;
    struct q9a_block_read *r=(struct q9a_block_read *)a;
    if(r->sector>=(uint64_t)(disk_end-disk_image)/512) return -1;
    unsigned char *sector=disk_image+r->sector*512,*buffer=r->buffer;
    if(op==Q9D_BLOCK_READ) { for(unsigned i=0;i<512;i++) buffer[i]=sector[i];return 0; }
    if(op==Q9D_BLOCK_WRITE && r->sector>=2048 && r->sector<2048+2*131072) {
        for(unsigned i=0;i<512;i++) sector[i]=buffer[i];return 0;
    }
    return -1;
}
static int link_module(void *ctx,const char *name,unsigned type,struct q9a_module_view *v)
{
    (void)ctx;
    if(type==15 && equal(name,"sd0")) *v=(struct q9a_module_view){dd_module,(size_t)(dd_end-dd_module),dd_info.exec_offset,dd_info.name_offset};
    else if(type==15 && (equal(name,"alias") || equal(name,"second"))) {
        unsigned char *p=equal(name,"alias")?alias:second;
        size_t size=(size_t)((p==alias?alias_end:second_end)-p);
        Q9X_ModuleInfo info;
        if(Q9X_ValidateModule(p,size,&info)) return -1;
        *v=(struct q9a_module_view){p,size,info.exec_offset,info.name_offset};
    }
    else if(type==13 && equal(name,"fatfm")) *v=(struct q9a_module_view){fat_module,(size_t)(fat_end-fat_module),fat_info.exec_offset,fat_info.name_offset};
    else if(type==14 && equal(name,"sdpi")) *v=(struct q9a_module_view){(const uint8_t *)(uintptr_t)block-88,128,88,0};
    else return -1;
    return 0;
}
static int64_t reject_start(void *ctx,uint64_t op,uintptr_t a,uintptr_t b)
{
    (void)ctx;(void)op;(void)a;(void)b;
    ++rejected;
    return -1;
}
static int instantiate(void *ctx,const struct q9a_module_view *view,uint64_t ceiling,struct q9a_native_allocation *out)
{
    (void)ctx;(void)ceiling;
    if(view->image==fat_module) {
        if(managers==1 && !rejected) {
            *out=(struct q9a_native_allocation){.instance={0,reject_start},.allocation=&rejected,.size=sizeof(rejected)};
            return 0;
        }
        if(managers>=2) return -1;
        unsigned char *data=fm_data[managers++];
        if(!q9a_data_initialize(fat_module,&fat_info,data,sizeof(fm_data[0]),
                                (uintptr_t)fat_module,(uintptr_t)data)) return -1;
        *out=(struct q9a_native_allocation){.instance={data,(q9a_driver_entry)(uintptr_t)(fat_module+fat_info.exec_offset)}};
    }
    else *out=(struct q9a_native_allocation){.instance={disk_image,block}};
    return 0;
}
static void unlink_module(void *ctx,const struct q9a_module_view *v) { (void)ctx;(void)v; }
static int64_t dispatch(unsigned service,uint64_t path,void *buffer,uint64_t count,uint64_t arg)
{
    static uint64_t token;
    struct q9a_io_request r={.service=service,.pid=1,.path=path,.buffer=(uintptr_t)buffer,.count=count,.argument=arg,.token=++token};
    return io.dispatch(io_data,&r);
}
int test(void)
{
    if(Q9X_ValidateModule(fat_module,(uint32_t)(fat_end-fat_module),&fat_info) ||
       Q9X_ValidateModule(dd_module,(uint32_t)(dd_end-dd_module),&dd_info)) return 1;
    if(!q9a_module_integrity(fat_module,(size_t)(fat_end-fat_module)) || !q9a_driver_profile(fat_module,&fat_info)) return 2;
    struct q9a_module_view view={dd_module,(size_t)(dd_end-dd_module),dd_info.exec_offset,dd_info.name_offset};
    struct q9a_block_descriptor descriptor;
    if(!q9a_block_descriptor_parse(&view,&descriptor) || descriptor.partition!=1 || descriptor.mode!=3) return 25;
    const unsigned offsets[]={14,24,40,44,48,52,68};
    for(unsigned i=0;i<sizeof(offsets)/sizeof(offsets[0]);i++) {
        unsigned char *byte=dd_module+dd_info.exec_offset+offsets[i],saved=*byte;
        *byte=255;int valid=q9a_block_descriptor_parse(&view,&descriptor);*byte=saved;
        if(valid) return 26;
    }
    struct q9a_io_dependencies deps={.allocate=allocate,.release=release,.path_limit=64,.remote_count=2,.system_device="/sd0",
        .link_module=link_module,.unlink_module=unlink_module,.instantiate=instantiate};
    if(q9a_ioman_start(io_data,sizeof(io_data),&deps,&io) || io.abi!=Q9A_IO_ABI) return 4;
    if(io.fork(io_data,1,0,"/dd",0)) return 5;
    __asm__ volatile("mov x28,#0x1234":::"memory");
    int64_t path=dispatch(Q9A_I_OPEN,0,"/dd",0,0x81);if(path<0) return 6;
    if(dispatch(Q9A_I_CLOSE,(uint64_t)path,0,0,0)) return 7;
    if(dispatch(Q9A_I_MAKDIR,0,"/dd/Q9TEST",0x333,0)) return 8;
    if(dispatch(Q9A_I_CHDIR,0,"/dd/Q9TEST",0,0)) return 9;
    if(dispatch(Q9A_I_CHDIR,0,"..",0,3)) return 34;
    /* q9sh passes Q9_UPDATE (3) for chd, including relative paths. */
    if(dispatch(Q9A_I_CHDIR,0,"q9test",0,3)) return 35;
    if(dispatch(Q9A_I_CHDIR,0,"/dd",0,Q9A_MODE_APPEND)!=-203) return 36;
    path=dispatch(Q9A_I_CREATE,0,"file.txt",0x333,3);if(path<0) return 10;
    if(dispatch(Q9A_I_WRITE,(uint64_t)path,"Hello FAT32\r",12,0)!=12) return 11;
    if(dispatch(Q9A_I_SEEK,(uint64_t)path,0,0,0)) return 12;
    unsigned char data[256];if(dispatch(Q9A_I_READ,(uint64_t)path,data,12,0)!=12) return 13;
    for(unsigned i=0;i<12;i++) if(data[i]!=(unsigned char)"Hello FAT32\r"[i]) return 14;
    if(dispatch(Q9A_I_GETSTT,(uint64_t)path,0,0,Q9A_SS_SIZE)!=12) return 15;
    if(dispatch(Q9A_I_GETSTT,(uint64_t)path,data,sizeof(data),Q9A_SS_FD) || data[12]!=12) return 16;
    int64_t dupe=dispatch(Q9A_I_DUP,(uint64_t)path,0,0,0);if(dupe<0) return 17;
    if(dispatch(Q9A_I_CLOSE,(uint64_t)path,0,0,0) || dispatch(Q9A_I_CLOSE,(uint64_t)dupe,0,0,0)) return 18;
    if(dispatch(Q9A_I_OPEN,0,"/second",0,0x81)>=0 || released!=1) return 37;
    path=dispatch(Q9A_I_OPEN,0,"/alias/q9test/file.txt",0,1);
    if(path<0 || managers!=1 || dispatch(Q9A_I_CLOSE,path,0,0,0)) return 38;
    path=dispatch(Q9A_I_OPEN,0,"/second",0,0x81);
    if(path<0 || managers!=2 || driver_starts!=1 || dispatch(Q9A_I_CLOSE,path,0,0,0)) return 39;
    if(dispatch(Q9A_I_MAKDIR,0,"/second/q9test",0x333,0)) return 40;
    path=dispatch(Q9A_I_CREATE,0,"/second/q9test/file.txt",0x333,3);
    if(path<0 || dispatch(Q9A_I_WRITE,path,"two",3,0)!=3 || dispatch(Q9A_I_CLOSE,path,0,0,0)) return 41;
    path=dispatch(Q9A_I_OPEN,0,"/sd0/q9test/file.txt",0,1);
    if(path<0 || dispatch(Q9A_I_GETSTT,path,0,0,Q9A_SS_SIZE)!=12 || dispatch(Q9A_I_CLOSE,path,0,0,0)) return 42;
    path=dispatch(Q9A_I_OPEN,0,"/second/q9test/file.txt",0,1);
    if(path<0 || dispatch(Q9A_I_GETSTT,path,0,0,Q9A_SS_SIZE)!=3 || dispatch(Q9A_I_CLOSE,path,0,0,0)) return 43;
    path=dispatch(Q9A_I_OPEN,0,".",0,0x81);if(path<0) return 19;
    if(dispatch(Q9A_I_READ,(uint64_t)path,data,32,0)!=32) return 20;
    struct q9a_fd_info fd={.id=(uint32_t)data[29]<<16|(uint32_t)data[30]<<8|data[31]};
    if(dispatch(Q9A_I_GETSTT,(uint64_t)path,&fd,sizeof(fd),Q9A_SS_FDINFO) || fd.fd[12]!=12) return 21;
    struct q9a_rename rename={.old_name="file.txt",.new_name="renamed.txt"};
    if(dispatch(Q9A_I_SETSTT,(uint64_t)path,&rename,sizeof(rename)-1,Q9A_SS_RENAME)!=-225) return 27;
    int64_t held=dispatch(Q9A_I_OPEN,0,"/dd/Q9TEST/file.txt",0,1);if(held<0) return 31;
    if(dispatch(Q9A_I_SETSTT,(uint64_t)path,&rename,sizeof(rename),Q9A_SS_RENAME)!=-253) return 32;
    if(dispatch(Q9A_I_CLOSE,(uint64_t)held,0,0,0)) return 33;
    if(dispatch(Q9A_I_SETSTT,(uint64_t)path,&rename,sizeof(rename),Q9A_SS_RENAME)) return 28;
    if(dispatch(Q9A_I_OPEN,0,"file.txt",0,1)!=-216) return 29;
    struct q9a_rename undo={.old_name="renamed.txt",.new_name="file.txt"};
    if(dispatch(Q9A_I_SETSTT,(uint64_t)path,&undo,sizeof(undo),Q9A_SS_RENAME)) return 30;
    if(dispatch(Q9A_I_CLOSE,(uint64_t)path,0,0,0)) return 22;
    if(dispatch(Q9A_I_DELETE,0,"file.txt",0,0)) return 23;
    uint64_t saved;__asm__ volatile("mov %0,x28":"=r"(saved));if(saved!=0x1234) return 24;
    io.exit(io_data,1);io.poll(io_data);return 0;
}
