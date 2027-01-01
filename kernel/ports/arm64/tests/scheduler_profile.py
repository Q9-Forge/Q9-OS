#!/usr/bin/env python3
"""Compare real queue code with the pre-optimization scheduler on host workloads.

Counts are queue-node visits, not elapsed guest CPU time. Selection/aging traces
must match the baseline exactly across process counts and policy settings.
"""
from pathlib import Path
import os,subprocess
root=Path(__file__).resolve().parents[1]
out=root/'build/scheduler-profile';out.mkdir(parents=True,exist_ok=True)
baseline=subprocess.check_output(['git','show','0a9d505:kernel/kernel_arm64/process_queue.h'],cwd=root,text=True)
current=(root.parents[1]/'native/process_queue.h').read_text()
policy=(root.parents[1]/'core/scheduler.h').read_text()
descriptor=(root.parents[1]/'native/process.h').read_text()
program=r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "abi.h"
static unsigned long long insert_visits,aging_visits,order_visits,priority_visits;
#include "profile-policy.h"
#include "profile-process.h"
#ifdef PROFILE_BASELINE
struct process_queue { struct process *head,*tail; };
static struct process_queue process_queues[Q9A_SUSPENDED+1];
#else
static struct q9_sched_link process_queues[Q9A_SUSPENDED+1];
#endif
static struct { uint16_t min_priority,max_age; } init_config;
#include "queue.h"

#ifdef PROFILE_BASELINE
#define first_in_queue(state) process_queues[state].head
#define next_in_queue(p) ((p)->queue_next)
#define profile_previous(p,prev) ((p)->queue_prev == (prev))
#define profile_tail(prev) (process_queues[Q9A_READY].tail == (prev))
#else
#define profile_previous(p,prev) ((p)->link.prev == ((prev) ? &(prev)->link : &process_queues[Q9A_READY]))
#define profile_tail(prev) (process_queues[Q9A_READY].prev == &(prev)->link)
#endif
int main(void) {
 const unsigned int counts[]={16,64,256,1024};
 for(unsigned int mode=0;mode<4;mode++)for(unsigned int c=0;c<4;c++) {
  unsigned int n=counts[c];struct process *tasks=calloc(n,sizeof(*tasks));assert(tasks);
  memset(process_queues,0,sizeof(process_queues));
  init_config.min_priority=mode==2?100:0;init_config.max_age=mode==2?140:0;
  for(unsigned int i=0;i<n;i++) {
   tasks[i].pid=i+1;tasks[i].priority=mode==3?65535-(i%2):mode?96+(i*37)%64:128;tasks[i].age=tasks[i].priority;
   set_state(tasks+i,Q9A_READY);
  }
  order_ready();
  insert_visits=aging_visits=order_visits=priority_visits=0;
  unsigned long long digest=0;
  for(unsigned int cycle=0;cycle<2000;cycle++) {
   struct process *p=first_in_queue(Q9A_READY);
   while(p && !may_run(p))p=next_in_queue(p);
   assert(p);digest=digest*131+p->pid;set_state(p,Q9A_RUNNING);
   (void)higher_priority_ready(p);make_ready(p);
   struct process *prev=0;
   for(struct process *q=first_in_queue(Q9A_READY);q;q=next_in_queue(q)) {
    assert(profile_previous(q,prev) && (!prev || prev->age>=q->age));
    digest=digest*131+q->pid+q->age;prev=q;
   }
   assert(profile_tail(prev));
  }
  printf("%u %u %llu %llu %llu %llu %llu\n",mode,n,aging_visits,order_visits,insert_visits,priority_visits,digest);
  free(tasks);
 }
 return 0;
}
'''
def run(name,code):
    folder=out/name;folder.mkdir(exist_ok=True)
    # Instrument generated copies only; the kernel has no profiling overhead.
    header=policy
    proc=descriptor.replace('#include "../core/', '#include "').replace('#include "scheduler.h"', '')
    flags=[]
    if name=='baseline':
        flags.append('-DPROFILE_BASELINE')
        proc=proc.replace('struct process {','struct process {\n    struct process *queue_prev, *queue_next;')
        code=code.replace('before=before->queue_next) { }','before=before->queue_next) { insert_visits++; }')
        code=code.replace('if(q->tail && q->tail->age<p->age)', 'if(q->tail && (insert_visits++,q->tail->age<p->age))')
        code=code.replace('    while(p) {','    while(p) {\n        order_visits++;')
        code=code.replace('other->age=q9a_sched_age(', 'other->age=(aging_visits++,q9a_sched_age(')
        code=code.replace('init_config.max_age);','init_config.max_age));')
        code=code.replace('if(may_run(other) &&', 'if((priority_visits++,may_run(other)) &&')
    else:
        header=header.replace('        if (tail_key > key)', '        ++insert_visits;\n        if (tail_key > key)')
        header=header.replace('                if (other_key > key)', '                ++insert_visits;\n                if (other_key > key)')
        header=header.replace('        if (prev && prev->age < node->age)', '        ++order_visits;\n        if (prev && prev->age < node->age)')
        header=header.replace('        other->age = aging', '        ++aging_visits;\n        other->age = aging')
        header=header.replace('        if ((int)node->priority > above', '        ++priority_visits;\n        if ((int)node->priority > above')
    (folder/'profile-policy.h').write_text(header)
    (folder/'profile-process.h').write_text(proc)
    (folder/'queue.h').write_text(code)
    (folder/'check.c').write_text(program)
    subprocess.run([os.environ.get('Q9A_HOST_CC','cc'),'-std=c11','-Wall','-Wextra','-Werror','-O2',
     *flags, '-fsanitize=address,undefined','-g','-I'+str(root),'-I'+str(root.parents[1]/'native'),'-I'+str(root.parents[1]/'core'),
     str(folder/'check.c'),'-o',str(folder/'check')],check=True)
    return [list(map(int,line.split())) for line in subprocess.check_output([str(folder/'check')],text=True).splitlines()]
before=run('baseline',baseline);after=run('current',current)
for old,new in zip(before,after):
    assert old[:2]==new[:2] and old[-1]==new[-1],(old,new)
    old_work=sum(old[2:5]);new_work=sum(new[2:5])
    print(f'mode={new[0]} runnable={new[1]} ready-maintenance visits {old_work} -> {new_work}; priority checks {new[5]}',flush=True)
print('PASS scheduler selection/aging traces match baseline; queue invariants and ASan/UBSan')
