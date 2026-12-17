#pragma once
#include "q9rt.h"
#include "q9boot_slots.h"
#include "q9io_abi.h"
#include "q9k_string.h"

static int equal(const void *a,const void *b,unsigned n)
{
    const uint8_t *x=a,*y=b;
    while(n--) if(*x++!=*y++) return 0;
    return 1;
}
static int move(int dir,const char *from,const char *to)
{
    struct q9a_rename names={0};
    memcpy(names.old_name,from,q9_strlen(from)+1);
    memcpy(names.new_name,to,q9_strlen(to)+1);
    return q9_setstat(dir,Q9A_SS_RENAME,&names);
}
static int remove_file(const char *path)
{
    int rc=q9_delete(path,Q9_WRITE);
    return rc==-Q9_ERR_PNNF?0:rc;
}

/* Never truncate an earlier recovery file or another installer's work. */
static int stage_file(const char *path,const uint8_t *src,unsigned size)
{
    int fd=q9_create(path,Q9_WRITE|Q9A_MODE_EXCL,Q9A_PERM_DEFAULT);
    if(fd<0) return -fd;
    int ok=1;
    while(size) {
        unsigned n=size>16384?16384:size;
        if(q9_write(fd,src,n)!=(int)n) { ok=0;break; }
        src+=n;
        size-=n;
    }
    if(q9_close(fd) || !ok) {
        remove_file(path);
        return Q9_ERR_NOTRDY;
    }
    return 0;
}
