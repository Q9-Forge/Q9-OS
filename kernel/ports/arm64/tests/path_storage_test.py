#!/usr/bin/env python3
#--------------------------------------------------------------------------------------------------
# File:         path_storage_test.py
#
# Description:  Verify directory sharing, transactional changes and allocation cleanup.
# Owner:        cla / afoe
# Version:      0.11
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-05| 0.11| Remove stale fixture fields from the state setup                           | luc
#---------+-----+--------------------------------------------------------------------------+------
from pathlib import Path
import os,subprocess
root=Path(__file__).resolve().parents[1];repo=root.parents[2]
out=root/'build/path-storage-test';out.mkdir(parents=True,exist_ok=True)
source=out/'check.c'
source.write_text(r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ioman/native/ioman.c"
static struct { void *p;size_t size; } blocks[128];
static size_t used;static int fail,fail_after=-1;static unsigned int opens,closes;static int wait_open,wait_close,bad_open;
static void *allocate(size_t size) {
 if(fail || !fail_after)return 0;
 if(fail_after>0)fail_after--;
 for(unsigned int i=0;i<128;i++)if(!blocks[i].p) {
  blocks[i].p=calloc(1,size);assert(blocks[i].p);blocks[i].size=size;used+=size;return blocks[i].p;
 }
 abort();
}
static void release(void *p,size_t size) {
 for(unsigned int i=0;i<128;i++)if(blocks[i].p==p) {
  assert(size==blocks[i].size);used-=size;blocks[i].p=0;free(p);return;
 }
 abort();
}
static int no_link(void *ctx,const char *n,unsigned int t,struct q9a_module_view *v)
{ (void)ctx;(void)n;(void)t;(void)v;return -221; }
static void no_unlink(void *ctx,const struct q9a_module_view *v) { (void)ctx;(void)v; }
static Q9IOMAN_Status open_dir(void *ctx,const char *name,Q9IOMAN_u16 mode,Q9IOMAN_u16 *path) {
 struct state *s=ctx;(void)mode;assert(name[0]=='/');opens++;
 if(wait_open)return status(s,Q9A_IO_AGAIN);
 if(bad_open)return status(s,-216);
 *path=7;return Q9IOMAN_OK;
}
static Q9IOMAN_Status close_dir(void *ctx,Q9IOMAN_u16 path) {
 struct state *s=ctx;assert(path==7);closes++;
 if(wait_close && !s->exiting)return status(s,Q9A_IO_AGAIN);
 return Q9IOMAN_OK;
}
static void snapshot(struct state *s,uint32_t pid,const char *data,const char *exec) {
 struct q9a_directories dirs;memset(&dirs,0xff,sizeof(dirs));
 struct q9a_io_request r={.service=Q9A_DIRECTORIES,.pid=pid,.buffer=(uintptr_t)&dirs,.count=sizeof(dirs)};
 assert(!dispatch(s,&r) && !strcmp(dirs.data,data) && !strcmp(dirs.execution,exec));
 assert(!dirs.data[255] && !dirs.execution[255]);
}
int main(void) {
 struct state s;struct q9a_io_ops io;
 struct q9a_io_dependencies deps={.allocate=allocate,.release=release,.path_limit=64,.link_module=no_link,.unlink_module=no_unlink};
 assert(!q9a_ioman_start(&s,sizeof(s),&deps,&io));
 assert(!fork_process(&s,1,0,"/dd",0));size_t root_used=used;
 assert(!fork_process(&s,2,1,0,0) && used-root_used==sizeof(struct process_paths));
 struct process_paths *parent=find(&s,1),*child=find(&s,2);
 assert(parent->directories[0]==child->directories[1] && parent->directories[0]->references==4);
 snapshot(&s,2,"/dd","/dd");
 s.remotes[0].attached=1;strcpy(s.remotes[0].name,"/dd");
 s.remotes[0].backend=(Q9IOMAN_BackendOps){.open=open_dir,.close=close_dir};
 assert(!q9ioman_register_backend(&s.manager,"/dd",&s.remotes[0].backend,&s));
 struct q9a_io_request r={.service=Q9A_I_CHDIR,.pid=2,.buffer=(uintptr_t)"/dd/child",.token=10};
 fail=1;assert(dispatch(&s,&r)==-207 && !opens && !child->chdir_name);fail=0;
 snapshot(&s,2,"/dd","/dd");
 wait_open=1;assert(dispatch(&s,&r)==Q9A_IO_AGAIN && child->chdir_name);
 size_t pending_used=used;assert(dispatch(&s,&r)==Q9A_IO_AGAIN && used==pending_used);
 struct q9a_io_request other=r;other.token=11;assert(dispatch(&s,&other)==-250 && used==pending_used);
 snapshot(&s,2,"/dd","/dd");cancel_reads(&s,2);assert(!child->chdir_name && used==root_used+sizeof(*child));
 wait_open=0;wait_close=1;assert(dispatch(&s,&r)==Q9A_IO_AGAIN && child->chdir_system);
 snapshot(&s,2,"/dd","/dd");cancel_reads(&s,2);assert(!child->chdir_name && !child->chdir_system);
 wait_close=0;bad_open=1;assert(dispatch(&s,&r)==-216 && !child->chdir_name);bad_open=0;
 assert(!dispatch(&s,&r));snapshot(&s,2,"/dd/child","/dd");snapshot(&s,1,"/dd","/dd");
 r.argument=Q9A_MODE_EXEC;r.buffer=(uintptr_t)"/dd/commands";r.token++;
 assert(!dispatch(&s,&r));snapshot(&s,2,"/dd/child","/dd/commands");
 exit_process(&s,1);snapshot(&s,2,"/dd/child","/dd/commands");
 fail=1;size_t before=used;assert(fork_process(&s,3,2,0,0)==-207 && used==before);fail=0;
 assert(!fork_process(&s,3,2,0,0));exit_process(&s,2);snapshot(&s,3,"/dd/child","/dd/commands");
 char longest[257];memset(longest,'a',sizeof(longest));memcpy(longest,"/dd/",4);longest[255]=0;
 r.pid=3;r.argument=0;r.buffer=(uintptr_t)longest;r.token++;
 assert(!dispatch(&s,&r));snapshot(&s,3,longest,"/dd/commands");
 size_t unchanged=used;longest[255]='a';longest[256]=0;r.token++;
 assert(dispatch(&s,&r)==-215 && used==unchanged);
 longest[255]=0;snapshot(&s,3,longest,"/dd/commands");
 fail_after=1;assert(fork_process(&s,4,0,"/dd",0)==-207 && !find(&s,4) && used==unchanged);fail_after=-1;
 assert(fork_process(&s,4,0,"relative",0)==-215 && !find(&s,4) && used==unchanged);
 exit_process(&s,3);assert(used==s.process_capacity*sizeof(*s.processes));
 release(s.processes,used);assert(!used);
 printf("PASS directory storage: per-process record %zu bytes, shared sized strings, independent changes, cancellation, OOM and exit cleanup; ASan/UBSan\n",sizeof(struct process_paths));
 return 0;
}
''')
subprocess.run([os.environ.get('Q9A_HOST_CC','cc'),'-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-g',
 '-I'+str(root),'-I'+str(root.parents[1]/'native'),'-I'+str(root.parents[1]/'core'),'-I'+str(repo),str(source),str(repo/'ioman/core/q9ioman.c'),'-o',str(out/'check')],check=True)
subprocess.run([str(out/'check')],check=True)
