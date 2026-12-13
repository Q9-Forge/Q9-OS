#!/usr/bin/env python3
"""Directory relocation, bookkeeping and transactional allocation failure."""
from pathlib import Path
import os,subprocess
root=Path(__file__).resolve().parents[1]
out=root/'build/module-table-test';out.mkdir(parents=True,exist_ok=True)
source=out/'check.c'
source.write_text(r'''
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "process.h"
#include "q9k_arena.h"
#include "q9errno.h"
struct module_state { uint16_t explicit_links; uint8_t debit,pinned; };
static Q9X_ModDirEntry bootstrap[64],*modules=bootstrap;
static struct module_state bootstrap_state[64],*module_state=bootstrap_state;
static Q9X_ModDir directory;
static void *module_storage;
static struct process live,retired,*table[1]={&live},**processes=table,*retired_current=&retired;
static unsigned int process_capacity=1;
static struct { unsigned int compat; } init_config;
static Q9X_Arena arena;
static int fail,allocations;
static uint32_t module_alloc(size_t *size,void **block) {
    allocations++;
    return fail?Q9_ERR_MEMFUL:Q9X_ArenaAlloc(&arena,size,block);
}
static void system_release(void *p,size_t size) { assert(!Q9X_ArenaFree(&arena,p,size)); }
#include "module_table.h"
int main(void) {
    void *ram=malloc(131072);assert(ram);
    Q9X_ArenaInit(&arena);assert(!Q9X_ArenaAddRegion(&arena,ram,131072));
    directory.entries=modules;directory.capacity=directory.count=64;
    for(unsigned int i=0;i<64;i++) {
        modules[i].info.size=100+i;modules[i].link_count=i;
        module_state[i].explicit_links=i;module_state[i].debit=i&1;module_state[i].pinned=(i>>1)&1;
    }
    live.module=modules+42;retired.module=modules+63;
    assert(!reserve_module_slots(1) && directory.capacity==128 && directory.entries==modules);
    assert(live.module==modules+42 && retired.module==modules+63);
    for(unsigned int i=0;i<64;i++) {
        assert(modules[i].info.size==100+i && modules[i].link_count==i);
        assert(module_state[i].explicit_links==i && module_state[i].debit==(i&1) && module_state[i].pinned==((i>>1)&1));
    }
    for(unsigned int i=64;i<128;i++) assert(!modules[i].module && !module_state[i].explicit_links && !module_state[i].debit);
    Q9X_ModDirEntry *old=modules;size_t available=arena.free_size;
    directory.count=128;fail=1;
    assert(reserve_module_slots(1)==Q9_ERR_MEMFUL && modules==old && directory.capacity==128 && arena.free_size==available);
    assert(live.module==modules+42 && retired.module==modules+63);
    fail=0;init_config.compat=8;int before=allocations;
    assert(reserve_module_slots(1)==Q9_ERR_DIRFUL && allocations==before && modules==old);
    init_config.compat=0;
    assert(!reserve_module_slots(129) && directory.capacity==512);
    assert(live.module==modules+42 && retired.module==modules+63 && module_state[42].explicit_links==42);
    system_release(module_storage,512*(sizeof(*modules)+sizeof(*module_state)));
    assert(arena.free_size==arena.total_size);free(ram);return 0;
}
''')
subprocess.run([os.environ.get('Q9A_HOST_CC','cc'),'-std=c11','-Wall','-Wextra','-Werror',
 '-fsanitize=address,undefined','-g','-I'+str(root),'-I'+str(root.parents[1]/'native'),'-I'+str(root.parents[1]/'core'),'-I'+str(root.parents[2]/'include'),str(source),
 str(root.parents[1]/'core/q9k_arena.c'),'-o',str(out/'check')],check=True)
subprocess.run([str(out/'check')],check=True)
print('PASS module relocation, primary pointers, sticky/explicit_links/pinned state, fixed mode and OOM rollback; ASan/UBSan')
