#include <assert.h>
#include <string.h>
#include "../../../include/q9boot_slots.h"

static int current,staged,backup,fail;
static int discard(const char *name)
{
    assert(!strcmp(name,"/dd/MODULES/netip.old"));
    if(fail==1) return -1;
    backup=0;
    return 0;
}
static int move(int dir,const char *from,const char *to)
{
    assert(dir==9);
    if(!strcmp(from,"netip")) {
        assert(!strcmp(to,"netip.old") && !backup);
        if(fail==2) return -1;
        backup=current;current=0;
    } else if(!strcmp(from,"netip.new")) {
        assert(!strcmp(to,"netip") && !current);
        if(fail>=3) return -1;
        current=staged;staged=0;
    } else {
        assert(!strcmp(from,"netip.old") && !strcmp(to,"netip") && !current);
        if(fail==4) return -1;
        current=backup;backup=0;
    }
    return 0;
}
int main(void)
{
    for(fail=0;fail<=4;fail++) {
        current=1;staged=2;backup=3;
        int rc=q9_publish_staged(9,1,"netip","netip.new","netip.old",
                                "/dd/MODULES/netip","/dd/MODULES/netip.old",discard,move);
        if(!fail) assert(!rc && current==2 && backup==1 && !staged);
        else if(fail==4) assert(rc==-2 && !current && backup==1 && staged==2);
        else assert(rc==-1 && current==1 && staged==2);
    }
    return 0;
}
