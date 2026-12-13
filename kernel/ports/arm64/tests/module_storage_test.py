#!/usr/bin/env python3
"""Check aligned file storage, exact arena accounting and low-memory fallback."""
from pathlib import Path
import os,subprocess
root=Path(__file__).resolve().parents[1]
out=root/'build/module-storage-test';out.mkdir(parents=True,exist_ok=True)
source=out/'check.c'
source.write_text(r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "q9k_arena.h"
#include "q9errno.h"
static Q9X_Arena state,*arena=&state;
static unsigned int calls;
static uint32_t module_alloc(size_t *size,void **data) { calls++;return Q9X_ArenaAlloc(arena,size,data); }
static void system_release(void *data,size_t size) { assert(!Q9X_ArenaFree(arena,data,size)); }
#include "module_storage.h"
int main(void) {
    unsigned char *ram=aligned_alloc(4096,1048576);assert(ram);
    /* Exercise every arena-granule offset within a page and both trim sides. */
    for(unsigned int offset=0;offset<4096;offset+=16) {
        Q9X_ArenaInit(arena);assert(!Q9X_ArenaAddRegion(arena,ram+offset,524288));
        for(size_t wanted=92;wanted<=262144;wanted=wanted==92?4097:262144) {
            size_t before=arena->free_size,size=wanted;void *data=0;unsigned int start=calls;
            assert(!module_file_allocate(&size,&data) && calls==start+1);
            assert(!((uintptr_t)data&4095) && size==(wanted+15)/16*16);
            assert(before-arena->free_size==size);
            memset(data,0x5a,size);system_release(data,size);
            assert(arena->free_size==before && Q9X_ArenaLargestFree(arena)==before);
            if(wanted==262144) break;
        }
    }
    /* Alignment reserve may fail even though the original unaligned read fits. */
    Q9X_ArenaInit(arena);assert(!Q9X_ArenaAddRegion(arena,ram+16,4096));
    size_t size=4096;void *data=0;unsigned int start=calls;
    assert(!module_file_allocate(&size,&data) && calls==start+2);
    assert(data==ram+16 && !arena->free_size);system_release(data,size);
    assert(Q9X_ArenaLargestFree(arena)==4096);
    size=8192;data=0;start=calls;
    assert(module_file_allocate(&size,&data)==Q9_ERR_MEMFUL && !data && calls==start+2);
    assert(arena->free_size==4096);
    free(ram);puts("PASS aligned file buffers: all page offsets, slack reclamation, exact free/coalescing and low-memory fallback; ASan/UBSan");
    return 0;
}
''')
subprocess.run([os.environ.get('Q9A_HOST_CC','cc'),'-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-g',
 '-I'+str(root),'-I'+str(root.parents[1]/'native'),'-I'+str(root.parents[1]/'core'),'-I'+str(root.parents[2]/'include'),str(source),str(root.parents[1]/'core/q9k_arena.c'),'-o',str(out/'check')],check=True)
subprocess.run([str(out/'check')],check=True)
