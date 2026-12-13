#!/usr/bin/env python3
"""Exact aging/eligibility boundaries and init scheduler-field validation."""
import os
from pathlib import Path
import subprocess
import sys

root=Path(__file__).resolve().parents[1]
sys.path.insert(0, str(Path(__file__).resolve().parents[4] / 'tools'))
from q9build.init_module import build_init
out=root/'build/scheduler-policy-test'
out.mkdir(parents=True,exist_ok=True)
source=out/'check.c'
source.write_text(r'''
#include "scheduler.h"
int main(void) {
    /* priority, age, minimum, maximum, expected age */
    const uint16_t cases[][5]={
        {100,100,0,0,101}, {100,65535,0,0,65535},
        {99,99,100,0,99}, {99,120,100,0,120}, {100,99,100,0,99},
        {100,139,0,140,140}, {100,140,0,140,140}, {100,150,0,140,140},
        {140,140,0,140,140}, {141,141,0,140,141}, {200,250,0,140,200},
        {65535,65535,0,140,65535}, {0,0,0,0,1}, {100,100,100,0,101}
    };
    for (unsigned int i=0;i<sizeof(cases)/sizeof(cases[0]);i++)
        if(q9a_sched_age(cases[i][0],cases[i][1],cases[i][2],cases[i][3])!=cases[i][4]) return i+1;
    if(q9a_sched_eligible(99,120,100) || q9a_sched_eligible(120,99,100) ||
       !q9a_sched_eligible(100,100,100)) return 50;
    return 0;
}
''')
env=dict(os.environ)
cc=env.get('Q9A_HOST_CC','cc')
if sys.platform=='darwin' and 'SDKROOT' not in env:
    env['SDKROOT']=subprocess.check_output(['xcrun','--show-sdk-path'],text=True).strip()
subprocess.run([cc,'-std=c11','-Wall','-Wextra','-Werror','-I'+str(root),'-I'+str(root.parents[1]/'native'),'-I'+str(root.parents[1]/'core'),str(source),'-o',str(out/'check')],check=True,env=env)
subprocess.run([str(out/'check')],check=True)
for field in ('system_priority','min_priority','max_age'):
    for value in (0,120,65535): build_init({field:value})
    for value in (-1,65536,True):
        try: build_init({field:value})
        except ValueError: pass
        else: raise AssertionError((field,value))
print('PASS scheduler policy: minimum gating, capped/strict aging, saturation and init bounds')
