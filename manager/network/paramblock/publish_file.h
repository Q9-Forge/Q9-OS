#pragma once
#include "install_file.h"

struct destination {
    const char *dir,*leaf,*path,*stage,*backup;
    unsigned type;
};
#ifndef Q9_PUBLISH_LIMIT
#define Q9_PUBLISH_LIMIT Q9_BOOT_LIMIT
#endif
static uint8_t verify_buffer[Q9_PUBLISH_LIMIT];
static int read_installed(const char *path)
{
    int fd=q9_open(path,Q9_READ);
    if(fd<0) return fd;
    uint32_t size=0,done=0;
    int ok=!q9_getstat(fd,Q9A_SS_SIZE,&size) && size && size<=sizeof verify_buffer;
    while(ok && done<size) {
        unsigned n=size-done;
        if(n>4096) n=4096;
        ok=q9_read(fd,verify_buffer+done,n)==(int)n;
        done+=n;
    }
    return q9_close(fd) || !ok ? -Q9_ERR_NOTRDY : (int)size;
}
static int publish_verified(const struct destination *d,const uint8_t *src,unsigned n,int old)
{
    if(!n || n>sizeof verify_buffer) return Q9_ERR_PARAM;
    if(old==(int)n && equal(src,verify_buffer,n)) return 0;
    int dir=q9_open(d->dir,Q9_READ|Q9_DIR);
    if(dir<0) return -dir;
    unsigned off=q9_strlen(d->dir)+1;
    /* The RAM boot group spans modules, so stage from owned storage. */
    memcpy(verify_buffer,src,n);
    int rc=stage_file(d->stage,verify_buffer,n);
    if(!rc) {
        if(read_installed(d->stage)!=(int)n || !equal(src,verify_buffer,n)) {
            remove_file(d->stage);rc=Q9_ERR_BMCRC;
        } else if(old<0 ? move(dir,d->stage+off,d->leaf) :
                  q9_publish_staged(dir,1,d->leaf,d->stage+off,d->backup+off,
                                    d->path,d->backup,remove_file,move)) {
            rc=Q9_ERR_NOTRDY;
        } else if(read_installed(d->path)!=(int)n || !equal(src,verify_buffer,n)) {
            if(!move(dir,d->leaf,d->stage+off) && old>0) move(dir,d->backup+off,d->leaf);
            rc=Q9_ERR_BMCRC;
        } else if(old>0 && q9_strieq(d->dir,"/dd/CMDS")) {
            rc=-remove_file(d->backup);
        }
    }
    int closed=q9_close(dir);
    return rc?rc:-closed;
}
