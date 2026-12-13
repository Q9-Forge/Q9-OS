#!/usr/bin/env python3
"""Profile deterministic simulated process/module churn using the shared arena.

Counts are free-block inspections, not timing estimates or a QEMU trace.
Instrumentation lives only in a generated host copy of the allocator.
"""
from pathlib import Path
import os,subprocess
root=Path(__file__).resolve().parents[1]
shared=root.parents[1]/'core'
out=root/'build/arena-profile';out.mkdir(parents=True,exist_ok=True)
source=(shared/'q9k_arena.c').read_text()
allocation='        if (current->size >= need) {'
traversal='        previous = current;\n        current = current->next;'
assert source.count(allocation)==1 and source.count(traversal)==1
source=source.replace(allocation,'        visits++;\n'+allocation)
source=source.replace(traversal,'        free_steps++;\n'+traversal)
(out/'arena_profile.c').write_text('static unsigned long long visits,free_steps;\n'+source)
(out/'profile.c').write_text(r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "arena_profile.c"
static unsigned char *pool;
static Q9X_Arena arena;
static unsigned long long digest,requests;
static void *get(size_t *n) {
 requests++;void *p=0;assert(!Q9X_ArenaAlloc(&arena,n,&p));
 digest=digest*131+((unsigned char *)p-pool);return p;
}
static unsigned int fragments(void) {
 unsigned int n=0;size_t total=0;
 for(Q9X_ArenaBlock *p=arena.free_list;p;p=p->next) {
  assert(p->size>=16 && !(p->size%16));total+=p->size;n++;
  if(p->next)assert((uintptr_t)p+p->size<(uintptr_t)p->next);
 }
 assert(total==arena.free_size);return n;
}
int main(void) {
 pool=aligned_alloc(4096,32*1024*1024);assert(pool);Q9X_ArenaInit(&arena);
 assert(!Q9X_ArenaAddRegion(&arena,pool,32*1024*1024));
 struct task { void *blocks[5];size_t sizes[5]; } slots[128]={0};
 unsigned int random=12345,peak=0;
 for(unsigned int cycle=0;cycle<40000;cycle++) {
  random=random*1664525+1013904223;unsigned int slot=(random>>16)%128;
  struct task *t=slots+slot;
  if(t->blocks[0]) for(unsigned int i=0;i<5;i++) {
   assert(!Q9X_ArenaFree(&arena,t->blocks[i],t->sizes[i]));t->blocks[i]=0;
  }
  if((random&3)!=0) {
   size_t sizes[5]={2048,1024,16384,96,4096+(random%8)*4096};
   for(unsigned int i=0;i<5;i++) { t->sizes[i]=sizes[i];t->blocks[i]=get(&t->sizes[i]); }
  }
  unsigned int f=fragments();if(f>peak)peak=f;
 }
 printf("requests=%llu visits=%llu free_steps=%llu peak_fragments=%u live_fragments=%u free=%zu largest=%zu digest=%llu\n",requests,visits,free_steps,peak,fragments(),arena.free_size,Q9X_ArenaLargestFree(&arena),digest);
 for(unsigned int slot=0;slot<128;slot++)for(unsigned int i=0;i<5;i++)if(slots[slot].blocks[i])assert(!Q9X_ArenaFree(&arena,slots[slot].blocks[i],slots[slot].sizes[i]));
 assert(arena.free_size==arena.total_size && fragments()==1);free(pool);return 0;
}
''')
subprocess.run([os.environ.get('Q9A_HOST_CC','cc'),'-std=c11','-Wall','-Wextra','-Werror','-O2',
 '-fsanitize=address,undefined','-g','-I'+str(shared),'-I'+str(root.parents[2]/'include'),str(out/'profile.c'),'-o',str(out/'profile')],check=True)
subprocess.run([str(out/'profile')],check=True)
print('PASS simulated churn: free-list ordering, accounting and full coalescing; ASan/UBSan')
