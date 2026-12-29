/* Local path policy shared by the service block and native request bindings. */
#include "../core/paths.h"
#include "../core/aliases.h"
#include <stdlib.h>
#include <assert.h>
#include <string.h>

static void discard(void *entry, size_t size)
{
    assert(((Q9_AliasList *)entry)->size == size);
    free(entry);
}

static void aliases(void)
{
    Q9_AliasList *list = NULL;
    char path[256];
    uint8_t pairs[64] = {0};
    assert(!alias_define(&list,"dd","/sd0",malloc,discard));
    assert(!alias_define(&list,"/play","/dd/GAMES",malloc,discard));
    assert(alias_define(&list,"DD","/play",malloc,discard) == Q9_ERR_BPNAM);
    assert(!alias_expand(list,"/PLAY/test",path) && !strcmp(path,"/sd0/GAMES/test"));
    assert(!alias_expand(list,"/play2",path) && !strcmp(path,"/play2"));
    assert(alias_read(list,pairs,7) == 7 && !pairs[0]);
    const char expected[] = "dd\0/sd0\0play\0/dd/GAMES";
    assert(alias_read(list,pairs,sizeof pairs) == sizeof expected);
    assert(!memcmp(pairs,expected,sizeof expected));
    memset(path,'a',255);
    memcpy(path,"/dd/",4);
    path[255] = 0;
    assert(alias_expand(list,path,path) == Q9_ERR_BPNAM);
    assert(!alias_define(&list,"dd","/x",malloc,discard));
    assert(!alias_expand(list,"/play",path) && !strcmp(path,"/x/GAMES"));
    assert(!alias_define(&list,"dd",NULL,malloc,discard) && !list->prev);
    assert(!alias_define(&list,"play",NULL,malloc,discard) && !list);
}

static int retain(void *context, uint32_t id)
{
    ++*(unsigned *)context;
    return id == 11; /* Simulate one failed backend reference. */
}

int main(void)
{
    aliases();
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
    assert(!q9_resolve(path,0,"/R0@") && !strcmp(path,"/r0@"));          /* raw device */
    assert(q9_resolve(path,0,"/r0@/file") == -215);
    assert(q9_resolve(path,0,"/@") == -215 && q9_resolve(path,0,"/r@0") == -215);
    assert(q9_resolve(path,0,"/dd/name\r") == -215);
    char name[253];
    memset(name,'x',sizeof(name));
    name[252] = 0;
    assert(q9_resolve(path,"/dd",name) == -215);
    name[251] = 0;
    assert(!q9_resolve(path,"/dd",name) && strlen(path) == 255);
    return 0;
}
