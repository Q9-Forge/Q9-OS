#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "boot_modules.h"
#include "../../../../../include/q9driver.h"
static FILE *disk;
static size_t disk_size;
static int fault;
int q9_pi_mailbox(volatile uint32_t *message) { (void)message;return 1; }
void q9_pi_video_put(unsigned char ch) { (void)ch; }
int64_t q9a_driver_dispatch(void *data,uint64_t op,uintptr_t a,uintptr_t b)
{
    (void)data;(void)b;
    if(op==Q9D_START) return 0;
    if(op==Q9D_BLOCK_INFO) { *(struct q9a_block_info *)a=(struct q9a_block_info){disk_size/512,512,0};return 0; }
    assert(op==Q9D_BLOCK_READ); /* Loader must never write. */
    const struct q9a_block_read *r=(const void *)a;
    if(fault || r->sector>=disk_size/512) return -1;
    return fseek(disk,(long)(r->sector*512),SEEK_SET) || fread(r->buffer,1,512,disk)!=512;
}
extern const char *q9_boot_sd(struct q9a_boot_info *,void *,size_t);
static int read_memory(void *context,void *out,size_t length)
{
    const unsigned char **p=context;memcpy(out,*p,length);*p+=length;return 0;
}
static int unpack(const unsigned char *source,size_t size,unsigned char *pool,size_t capacity)
{
    struct q9a_boot_module modules[Q9_BOOT_MAX_MODULES];
    struct q9a_boot_info info;
    const unsigned char *kernel;size_t kernel_size;
    int result=q9_boot_bundle(read_memory,&source,size,pool,capacity,modules,&info,&kernel,&kernel_size);
    if(!result) {
        assert(info.magic==Q9A_BOOT_MAGIC && info.count && kernel==pool);
        assert(q9a_module_integrity(kernel,kernel_size));
        for(size_t i=0;i<info.count;i++) {
            assert(!((uintptr_t)modules[i].start&4095));
            assert(q9a_module_integrity(modules[i].start,modules[i].end-modules[i].start));
        }
    }
    return result;
}
int main(int argc,char **argv)
{
    assert(argc==3);
    disk=fopen(argv[1],"rb");assert(disk);fseek(disk,0,SEEK_END);disk_size=(size_t)ftell(disk);
    unsigned char *buffer=malloc(Q9A_BOOT_FILE_LIMIT),*pool;
    assert(buffer && !posix_memalign((void **)&pool,4096,Q9A_BOOT_FILE_LIMIT));
    struct q9a_boot_info info;
    if(!strcmp(argv[2],"read-error")) fault=1;
    const char *error=q9_boot_sd(&info,buffer,Q9A_BOOT_FILE_LIMIT);
    if(!strcmp(argv[2],"normal") || !strcmp(argv[2],"backup") || !strcmp(argv[2],"corrupt-module")) {
        assert(!error && info.magic==Q9A_BOOT_FILE_MAGIC && (const void *)info.modules==buffer);
        if(!strcmp(argv[2],"corrupt-module")) {
            /* Storage loader accepts the bytes; kernel module validation rejects them. */
            assert(unpack(buffer,info.count,pool,Q9A_BOOT_FILE_LIMIT));
        } else {
            assert(!unpack(buffer,info.count,pool,Q9A_BOOT_FILE_LIMIT));
            assert(unpack(buffer,info.count-1,pool,Q9A_BOOT_FILE_LIMIT));
            assert(unpack(buffer,info.count,pool,4096));
            assert(unpack(buffer,0,pool,Q9A_BOOT_FILE_LIMIT));
            unsigned char saved=buffer[4];buffer[4]=1;
            assert(unpack(buffer,info.count,pool,Q9A_BOOT_FILE_LIMIT));buffer[4]=saved;
            buffer[100]^=1;assert(unpack(buffer,info.count,pool,Q9A_BOOT_FILE_LIMIT));
        }
    } else assert(error);
    free(pool);free(buffer);fclose(disk);puts(argv[2]);return 0;
}
