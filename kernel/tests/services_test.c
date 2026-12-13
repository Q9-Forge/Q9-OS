/* Run the internal services against the real arena and module directory. */
#include "q9k_services.h"
#include "q9k_sleep.h"
#include "q9errno.h"
#include <assert.h>
#include <string.h>

static unsigned attempts;
static int reclaim(void) { ++attempts; return 1; }

static void memory_services(void)
{
    _Alignas(16) unsigned char pool[512];
    Q9X_Arena arena;
    Q9_MemoryBlock slots[2] = {{0}}, other[2] = {{0}}, grant, released;
    Q9_Memory owner = {&arena,slots,2,reclaim};
    Q9_Memory stranger = {&arena,other,2,0};
    Q9X_ArenaInit(&arena);
    memset(pool,0xa5,sizeof(pool));
    assert(!Q9X_ArenaAddRegion(&arena,pool,sizeof(pool)));
    assert(q9_request_memory(owner,0,0,0,&grant)==Q9_ERR_PARAM);
    assert(q9_request_memory(owner,513,0,1,&grant)==Q9_ERR_MEMFUL);
    assert(attempts==1 && !slots[0].address);
    assert(!q9_request_memory(owner,17,0,1,&grant));
    assert(grant.size==32 && slots[0].address==grant.address);
    for (size_t i=0;i<grant.size;i++) assert(!((unsigned char *)grant.address)[i]);
    assert(q9_return_memory(stranger,grant.address,17,0)==Q9_ERR_BPADDR);
    assert(q9_return_memory(owner,grant.address,16,0)==Q9_ERR_BPADDR);
    assert(q9_return_memory(owner,grant.address,SIZE_MAX,0)==Q9_ERR_BPADDR);
    assert(!q9_return_memory(owner,grant.address,0,0));
    /* Simulate a rejected arena return after a valid ownership lookup. */
    Q9X_Arena empty;
    Q9X_ArenaInit(&empty);
    Q9_Memory invalid = owner;
    invalid.arena = &empty;
    assert(q9_return_memory(invalid,grant.address,17,0)==Q9_ERR_BPADDR);
    assert(slots[0].address==grant.address && slots[0].size==32);
    assert(!q9_return_memory(owner,grant.address,17,&released));
    assert(released.address==grant.address && released.size==32);
    assert(q9_return_memory(owner,grant.address,17,0)==Q9_ERR_BPADDR);
    assert(!q9_request_memory(owner,16,0,0,&grant));
    assert(!q9_request_memory(owner,UINT32_MAX,1,1,&grant));
    assert(grant.size==496 && !arena.free_size);
    assert(q9_request_memory(owner,16,0,1,&grant)==Q9_ERR_MEMFUL && attempts==1);
    q9_release_memory(owner);
    assert(Q9X_ArenaLargestFree(&arena)==sizeof(pool));
    assert(!slots[0].address && !slots[1].address);
    Q9_Memory system = {.arena=&arena};
    assert(!q9_request_memory(system,1,0,0,&grant));
    assert(!q9_return_memory(system,grant.address,1,0));
}

static uint32_t deny(const Q9X_ModDirEntry *entry)
{
    assert(!entry->link_count);
    return Q9_ERR_PERMIT;
}

static void module_services(void)
{
    Q9X_ModDir directory;
    Q9X_ModDirEntry entry;
    Q9_Link link = {0};
    const uint8_t bytes[] = "example";
    Q9X_ModDirInit(&directory,&entry,1);
    entry.module=bytes;
    entry.info=(Q9X_ModuleInfo){.type=1,.language=1,.attributes=128,.revision=2,.exec_offset=4};
    assert(q9_link(&directory,"missing",0,0,0,&link)==Q9_ERR_MNF);
    assert(q9_link(&directory,"example",1,2,0,&link)==Q9_ERR_MNF);
    assert(q9_link(&directory,"example",0,0,deny,&link)==Q9_ERR_PERMIT);
    assert(!entry.link_count && !link.entry);
    assert(!q9_link(&directory,"EXAMPLE",1,1,0,&link));
    assert(link.header==bytes && link.execution==(uintptr_t)(bytes+4));
    assert(link.type_language==0x101 && link.attributes_revision==0x8002);
    assert(link.entry==&entry && entry.link_count==1);
    entry.link_count=UINT16_MAX;
    assert(q9_link(&directory,"example",0,0,0,&link)==Q9_ERR_MODBSY);
    assert(entry.link_count==UINT16_MAX);
}

int main(void)
{
    uint16_t priority=3, age=8;
    uint32_t level=0;
    assert(q9_set_priority(7,0,8,4,&priority,&age)==Q9_ERR_IPRCID);
    assert(q9_set_priority(7,1,8,65536,&priority,&age)==Q9_ERR_PARAM);
    assert(priority==3 && age==8);
    assert(!q9_set_priority(7,1,8,4,&priority,&age) && priority==4 && age==4);
    assert(!q9_set_priority(7,0,7,0,&priority,&age) && !priority && !age);
    assert(!q9_signal_mask(&level,UINT32_MAX,UINT16_MAX,1) && !level);
    assert(!q9_signal_mask(&level,1,UINT16_MAX,1) && level==1);
    level=UINT16_MAX;
    assert(!q9_signal_mask(&level,1,UINT16_MAX,1) && level==UINT16_MAX);
    level=UINT32_MAX;
    assert(q9_signal_mask(&level,1,UINT32_MAX,0)==Q9_ERR_PARAM && level==UINT32_MAX);
    assert(q9_signal_mask(&level,2,UINT32_MAX,0)==Q9_ERR_PARAM);
    assert(!q9_signal_mask(&level,0,UINT32_MAX,0) && !level);
    assert(q9_sleep_ticks(0x80000000,100,Q9_SLEEP_FLOOR)==0);
    assert(q9_sleep_ticks(0x80000000,100,Q9_SLEEP_CEILING)==1);
    assert(q9_sleep_ticks(0x80000003,100,Q9_SLEEP_CEILING)==2);
    assert(q9_sleep_ticks(0x80000003,100,Q9_SLEEP_FLOOR)==1);
    assert(q9_sleep_ticks(UINT32_MAX,UINT32_MAX,Q9_SLEEP_CEILING)==UINT32_MAX);
    memory_services();
    module_services();
    return 0;
}
