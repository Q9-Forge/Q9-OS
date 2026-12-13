#!/usr/bin/env python3
"""Bounded candidate sizing, including malformed tails, and metadata profiling."""
from pathlib import Path
import os
import subprocess
root=Path(__file__).resolve().parents[1]
out=root/'build/module-candidates-test';out.mkdir(parents=True,exist_ok=True)
source=out/'check.c'
source.write_text(r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "module_candidates.h"
static void length(unsigned char *p,uint32_t n) {
    for(unsigned int i=0;i<4;i++) p[4+i]=(unsigned char)(n>>(i*8));
}
int main(void) {
    assert(!module_candidate_count(0,0));
    /* Exact allocations let ASan catch a header read beyond a truncated tail. */
    for(unsigned int tail=1;tail<92;tail++) {
        unsigned char *file=calloc(1,92+tail);assert(file);length(file,92);
        assert(module_candidate_count(file,92+tail)==2);free(file);
    }
    unsigned char file[276]={0};length(file,92);length(file+92,92);length(file+184,92);
    assert(module_candidate_count(file,sizeof(file))==3);
    for(uint32_t bad=0;bad<92;bad++) {
        length(file+92,bad);assert(module_candidate_count(file,sizeof(file))==2);
    }
    length(file+92,185);assert(module_candidate_count(file,sizeof(file))==2);
    length(file+92,UINT32_MAX);assert(module_candidate_count(file,sizeof(file))==2);
    unsigned char *large=calloc(1,262144);assert(large);length(large,262144);
    assert(module_candidate_count(large,262144)==1);
    size_t old=(262144/92)*sizeof(struct module_candidate);
    printf("256 KiB single module: candidate arena storage %zu -> 0 bytes (one %zu-byte stack entry)\n",old,sizeof(struct module_candidate));
    /* Many small modules still get one slot each, rather than truncating the table. */
    memset(large,0,262144);
    for(unsigned int i=0;i<512;i++) length(large+512*i,512);
    assert(module_candidate_count(large,262144)==512);
    printf("512-module bundle: candidate arena storage %zu -> %zu bytes\n",old,512*sizeof(struct module_candidate));
    free(large);puts("PASS candidate sizing: truncated headers, invalid lengths, maximum file and large bundles; ASan/UBSan");
    return 0;
}
''')
subprocess.run([os.environ.get('Q9A_HOST_CC','cc'),'-std=c11','-Wall','-Wextra','-Werror',
 '-fsanitize=address,undefined','-g','-I'+str(root),'-I'+str(root.parents[1]/'native'),'-I'+str(root.parents[1]/'core'),str(source),'-o',str(out/'check')],check=True)
subprocess.run([str(out/'check')],check=True)
