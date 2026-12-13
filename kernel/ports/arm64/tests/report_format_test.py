#!/usr/bin/env python3
#--------------------------------------------------------------------------------------------------
# File:         report_format_test.py
#
# Description:  Verify ARM64 process and memory report formatting.
# Owner:        cla / afoe
# Version:      0.11
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-05| 0.11| Update zero-owner output to its native 0.0 representation                   | luc
#---------+-----+--------------------------------------------------------------------------+------
from pathlib import Path
import os
import shutil
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
tools = Path(os.environ.get('Q9_TOOLS_ROOT', root.parents[3]/'Q9-Tools'))
out = root/'build/report-format-test'
out.mkdir(parents=True, exist_ok=True)
shutil.copyfile(tools/'ports/common/include/process.h', out/'process.h')
shutil.copyfile(tools/'ports/common/include/types.h', out/'types.h')
(out/'abi.h').write_text(f'#include "{root.parents[1] / "native/abi.h"}"\n')
shutil.copyfile(root.parents[1]/'native/execution_profile.h', out/'execution_profile.h')
(out/'snapshots.c').write_text(r'''
#include <string.h>
#include <process.h>
#include "abi.h"
error_code _os_get_prtbl(void *buffer, u_int32 *size) {
    u_int32 ids[] = {6, 1, 2, 3, 4, 5, 6};
    if (*size < sizeof(ids)) return 1;
    memcpy(buffer, ids, sizeof(ids)); *size = sizeof(ids); return 0;
}
error_code _os_gprdsc(process_id id, struct q9_process_snapshot *p, u_int32 *size) {
    if (id < 1 || id > 6 || *size < sizeof(*p)) return 1;
    memset(p, 0, sizeof(*p)); p->p_prior=128; p->p_id=id; p->p_pid=1; p->p_state=id;
    p->p_status=130; p->p_datasz=2304; p->p_uticks=6006; p->p_sticks=0;
    p->p_age_ticks=366100; p->p_last=Q9A_SLEEP; p->p_fcalls=5; p->p_icalls=3;
    p->p_rbytes=17; p->p_wbytes=33; p->p_preemptions=7;
    strcpy(p->p_name,"fixture"); *size=sizeof(*p); return 0;
}
struct info {u_int32 minimum_block, fragments, total_ram, total_free;};
error_code q9_gblkmp(void *buffer, struct info *info) {
    u_int32 blocks[]={0x40200300,16,0x40500000,1023};
    memcpy(buffer,blocks,sizeof(blocks)); info->minimum_block=16; info->fragments=2;
    info->total_ram=2097152; info->total_free=1039; return 0;
}
''')
cc = os.environ.get('Q9A_HOST_CC') or (subprocess.check_output(['xcrun', '--find', 'clang'], text=True).strip() if sys.platform == 'darwin' else 'cc')
for tool in ('procs', 'mfree'):
    subprocess.run([cc, '-std=c11', '-Wall', '-Wextra', '-Werror', '-D__Q9_NATIVE64__=1',
        '-I'+str(out), str(tools/'SYSTEM'/tool/(tool+'.c')), str(out/'snapshots.c'), '-o', str(out/tool)], check=True)

#--------------------------------------------------------------------------------------------------
# Function:     run
# Description:  Run one report command and check its exit status.
# Parameter:    tool                                 command name
#               *args                                command-line arguments
#               status                               expected status
# Return:       bytes                                output with normalized line endings
#--------------------------------------------------------------------------------------------------
def run(tool, *args, status=0):
    result = subprocess.run([str(out/tool), *args], capture_output=True)
    assert result.returncode == status, (tool, args, result.stdout, result.stderr)
    return result.stdout.replace(b'\r', b'\n')

regular = run('procs')
rows = [line.split() for line in regular.splitlines() if line.split() and line.split()[0].isdigit()]
assert len(rows) == 6 and [r[6] for r in rows] == [b'a', b'*', b'w', b'w', b's', b'z']
assert all(r[2:5] == [b'0.0', b'128', b'2.25k'] and r[7:9] == [b'01:00.06', b'1:01:01'] for r in rows)
assert rows[-1][5] == b'130' and all(r[5] == b'0' for r in rows[:-1])
assert len([line for line in run('procs','2').splitlines() if line.split() and line.split()[0].isdigit()]) == 1
alternate = run('procs','-a')
assert b'CPU Time' not in alternate and b'F$calls' in alternate
assert all(line.split()[2:8] == [b'0',b'5',b'3',b'Sleep',b'17',b'33']
    for line in alternate.splitlines() if line.split() and line.split()[0].isdigit())
both = run('procs','-bx')
assert b'CPU Time' in both and b'F$calls' in both and both.count(b'Preemptions 7') == 6
run('procs','1junk',status=1)
run('procs','4294967296',status=1)
run('procs','99',status=1)
assert run('mfree').strip() == b'Current total free RAM:     1.01 KB'
summary = run('mfree','-s')
assert b'16 B' in summary and b'2.00 MB' in summary and b'Free memory map:' not in summary
extended = run('mfree','-e')
assert b'Number of memory segments: 2' in extended and b'Segment Address' in extended
assert b'$0000000040200300 $0000000000000010 16 B' in extended
assert b'$0000000040500000 $00000000000003ff 1023 B' in extended
assert b'Color' not in extended and b'Prio' not in extended
print('PASS Q9 process tables, states, filtering, times, counters and memory report rounding/map sizes')
