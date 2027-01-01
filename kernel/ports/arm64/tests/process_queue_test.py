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
static struct q9_sched_link process_queues[Q9A_SUSPENDED+1];
static struct { uint16_t min_priority,max_age; } init_config;
#include "process_queue.h"
static struct process tasks[64];
static uint32_t seed=0x9a647;
static uint32_t random_value(void) { seed=seed*1664525+1013904223;return seed; }
static void check(void) {
    unsigned char seen[64]={0};
    for(unsigned int state=1;state<=Q9A_SUSPENDED;state++) {
        struct process *prev=0;
        for(struct process *p=first_in_queue(state);p;p=next_in_queue(p)) {
            assert(state!=Q9A_RUNNING && state!=Q9A_SUSPENDED);
            assert(p>=tasks && p<tasks+64 && !seen[p-tasks]++);
            assert(p->state==state && p->link.prev==(prev ? &prev->link : &process_queues[state]));
            if(prev && state==Q9A_READY) assert(prev->age>=p->age);
            if(prev && state==Q9A_SLEEPING) assert(prev->wake<=p->wake);
            if(prev && state==Q9A_WAITING) assert(prev->wait_deadline<=p->wait_deadline);
            prev=p;
        }
        assert(!prev || process_queues[state].prev==&prev->link);
    }
    for(unsigned int i=0;i<64;i++) {
        struct process *p=&tasks[i];
        assert(seen[i]==(p->state && p->state!=Q9A_RUNNING && p->state!=Q9A_SUSPENDED));
        if(!seen[i]) assert(!p->link.next || p->link.next==&p->link);
        int higher=0;
        for(unsigned int j=0;j<64;j++)
            if(tasks[j].state==Q9A_READY && may_run(&tasks[j]) && tasks[j].priority>p->priority) higher=1;
        assert(higher_priority_ready(p)==higher);
        if(higher) assert(pick_ready(p->priority));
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
