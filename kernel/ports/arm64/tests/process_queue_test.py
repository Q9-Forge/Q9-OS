#!/usr/bin/env python3
"""Check real queue code under randomized state, priority and policy changes."""
import os
from pathlib import Path
import subprocess
root=Path(__file__).resolve().parents[1]
out=root/'build/process-queue-test';out.mkdir(parents=True,exist_ok=True)
source=out/'check.c'
source.write_text(r'''
#include <stdint.h>
#include <assert.h>
#include <string.h>
#include "abi.h"
#include "scheduler.h"
#include "process.h"
struct process_queue { struct process *head,*tail; };
static struct process_queue process_queues[Q9A_SUSPENDED+1];
static struct { uint16_t min_priority,max_age; } init_config;
#include "process_queue.h"
static struct process tasks[64];
static uint32_t seed=0x9a647;
static uint32_t random_value(void) { seed=seed*1664525+1013904223;return seed; }
static void check(void) {
    unsigned char seen[64]={0};
    for(unsigned int state=1;state<=Q9A_SUSPENDED;state++) {
        struct process *prev=0;
        for(struct process *p=process_queues[state].head;p;p=p->queue_next) {
            assert(state!=Q9A_RUNNING && state!=Q9A_SUSPENDED);
            assert(p>=tasks && p<tasks+64 && !seen[p-tasks]++);
            assert(p->state==state && p->queue_prev==prev);
            if(prev && state==Q9A_READY) assert(prev->age>=p->age);
            if(prev && state==Q9A_SLEEPING) assert(prev->wake<=p->wake);
            if(prev && state==Q9A_WAITING) assert(prev->wait_deadline<=p->wait_deadline);
            prev=p;
        }
        assert(process_queues[state].tail==prev);
    }
    for(unsigned int i=0;i<64;i++) {
        struct process *p=&tasks[i];
        assert(seen[i]==(p->state && p->state!=Q9A_RUNNING && p->state!=Q9A_SUSPENDED));
        if(!seen[i]) assert(!p->queue_prev && !p->queue_next);
        int higher=0;
        for(unsigned int j=0;j<64;j++)
            if(tasks[j].state==Q9A_READY && may_run(&tasks[j]) && tasks[j].priority>p->priority) higher=1;
        assert(higher_priority_ready(p)==higher);
    }
}
int main(void) {
    for(unsigned int step=0;step<20000;step++) {
        struct process *p=&tasks[random_value()%64];
        unsigned int op=(random_value()>>16)%5;
        if(op==0) make_ready(p);
        else if(op==1) {
            /* Detach before changing deadline keys. */
            set_state(p,Q9A_SUSPENDED);
            p->wake=random_value()%100;p->wait_deadline=random_value()%100;
            set_state(p,(random_value()>>16)%8);
        } else if(op==2) {
            p->priority=p->age=(uint16_t)(random_value()%256);
            if(p->state==Q9A_READY) set_state(p,Q9A_READY);
        } else if(op==3) {
            init_config.min_priority=(random_value()>>16)%128;
            init_config.max_age=(random_value()&1)?140:0;
            for(unsigned int i=0;i<64;i++) if(tasks[i].state==Q9A_READY)
                tasks[i].age=q9a_sched_age(tasks[i].priority,tasks[i].age,init_config.min_priority,init_config.max_age);
            order_ready();
        } else set_state(p,Q9A_FREE);
        check();
    }
    for(unsigned int i=0;i<64;i++) set_state(&tasks[i],Q9A_FREE);
    check();return 0;
}
''')
subprocess.run([os.environ.get('Q9A_HOST_CC','cc'),'-std=c11','-Wall','-Wextra','-Werror',
 '-fsanitize=address,undefined','-g','-I'+str(root.parents[1]/'core'),'-I'+str(root),'-I'+str(root.parents[1]/'native'),str(source),'-o',str(out/'check')],check=True)
subprocess.run([str(out/'check')],check=True)
print('PASS 20,000 queue transitions: membership, ordering, deadlines and eligibility; ASan/UBSan')
