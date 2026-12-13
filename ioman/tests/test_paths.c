/* Local path policy shared by the service block and native request bindings. */
#include "../core/paths.h"
#include <assert.h>
#include <string.h>

static int retain(void *context, uint32_t id)
{
    ++*(unsigned *)context;
    return id == 11; /* Simulate one failed backend reference. */
}

int main(void)
{
    uint32_t slots[] = {7,0,11}, extended[] = {9,10}, child[5] = {0};
    struct q9_paths parent = {slots,extended,3,2}, copy = {child,0,5,0};
    assert(q9_path_count(parent) == 5 && q9_free_path(parent) == 1);
    assert(!q9_path_slot(parent,5) && !q9_path_slot(parent,UINT64_C(1)<<32));
    assert(q9_system_path(parent,3) == 9);
    unsigned calls = 0;
    q9_inherit_paths(copy,parent,4,&calls,retain);
    assert(calls == 3 && child[0] == 7 && !child[1] && !child[2]);
    assert(child[3] == 9 && !child[4]);
    assert(q9_retain_slot(copy,0,9,&calls,retain)==201 && child[0]==7);
    assert(q9_retain_slot(copy,5,9,&calls,retain)==201);
    assert(q9_retain_slot(copy,1,0,&calls,retain)==201 && calls==3);
    assert(q9_retain_slot(copy,1,11,&calls,retain)==1 && !child[1] && calls==4);
    assert(!q9_retain_slot(copy,1,7,&calls,retain) && child[1]==7 && calls==5);
    slots[1] = 5;
    assert(q9_free_path(parent) == 5);
    extended[1] = 0;
    assert(q9_free_path(parent) == 4);

    char path[256];
    assert(!q9_resolve(path,"/dd/CMDS","../Games//./Walk"));
    assert(!strcmp(path,"/dd/Games/Walk"));
    assert(!q9_resolve(path,0,"/DD/one/two/..../File"));
    assert(!strcmp(path,"/dd/File"));
    assert(q9_resolve(path,0,"relative") == -215);
    assert(q9_resolve(path,0,"/dd/name\r") == -215);
    assert(!q9_resolve_disk(path,"/sd0",0,"//Dd/../CMDS/dd") && !strcmp(path,"/sd0/CMDS/dd"));
    assert(!q9_resolve_disk(path,"/dw0",0,"/dd2/X") && !strcmp(path,"/dd2/X"));
    assert(!q9_resolve_disk(path,"/sd0","/dw0","dd/File") && !strcmp(path,"/dw0/dd/File"));
    assert(q9_resolve_disk(path,"/bad/target",0,"/dd")==-215);
    char name[253];
    memset(name,'x',sizeof(name));
    name[252] = 0;
    assert(q9_resolve(path,"/dd",name) == -215);
    name[251] = 0;
    assert(!q9_resolve(path,"/dd",name) && strlen(path) == 255);
    assert(q9_resolve_disk(path,"/sd0",0,"/dd/")==0);
    char full[256]="/dd/";
    memcpy(full+4,name,252);
    assert(q9_resolve_disk(path,"/sd0",0,full)==-215);
    return 0;
}
