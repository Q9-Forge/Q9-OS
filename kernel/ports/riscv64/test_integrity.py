#!/usr/bin/env python3
"""Run the shared resident-module check while exercising RV64 Q9 in QEMU."""
from pathlib import Path
import os
import signal
import subprocess
import sys
import tempfile

here = Path(__file__).resolve().parent
sys.path[:0] = [str(here.parents[2]/'tools/image'/kind) for kind in ('common','x86')]
from resident_integrity import resident_snapshot, assert_resident_unchanged
from test_usb import exchange

with tempfile.TemporaryDirectory(prefix='q9-rv-integrity-') as temp:
    work = Path(temp)
    # An explicit build directory can be reused without writing to its disk image.
    build = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else work/'build'
    with subprocess.Popen(['sh',str(here/'run_rfm.sh'),str(build),str(work/'share')],
                          stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,
                          start_new_session=True) as vm:
        try:
            boot = exchange(vm,timeout=120)
            assert b'Q9-OS/' in boot, boot

            def command(line):
                return exchange(vm, line)

            before = resident_snapshot(command, transient_mdir=True)
            assert b'Persistent RV64 Q9 storage' in command('list /dd/hello.txt')
            assert b'Module Directory' in command('mdir')
            assert b'sysgo' in command('procs')
            after = resident_snapshot(command, transient_mdir=True)
            assert_resident_unchanged(before, after)
            print(f'PASS all {len(after)} checked resident module CRCs after RV64 disk and process exercises')
        finally:
            if vm.poll() is None:
                os.killpg(vm.pid, signal.SIGTERM)
