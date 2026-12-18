#!/usr/bin/env python3
"""Exercise Q9/KVM on an SSH-accessible aarch64 Linux host, using real DriveWire."""
import argparse
import os
from pathlib import Path
import re
import selectors
import shlex
import subprocess
import time

args=argparse.ArgumentParser()
args.add_argument('ssh_host',help='SSH destination, e.g. pi@raspberrypi.local')
args.add_argument('--drivewire-host',required=True)
args.add_argument('--drivewire-port',type=int,default=65506)
args.add_argument('--runner',default='q9/run.sh',help='path relative to SSH home, or absolute')
args.add_argument('--log',default='pi400-console.log')
opt=args.parse_args()
assert 0<opt.drivewire_port<65536
remote='timeout 120s env Q9A_DRIVEWIRE_HOST='+shlex.quote(opt.drivewire_host)+' Q9A_DRIVEWIRE_PORT='+str(opt.drivewire_port)+' sh '+shlex.quote(opt.runner)
p=subprocess.Popen(['ssh','-o','BatchMode=yes',opt.ssh_host,remote],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
s=selectors.DefaultSelector();s.register(p.stdout,selectors.EVENT_READ);log=bytearray()
def expect(marker,start=0,timeout=30):
    end=time.monotonic()+timeout
    while marker not in log[start:]:
        if time.monotonic()>end:raise AssertionError(bytes(log[-8000:]))
        for key,_ in s.select(max(0,end-time.monotonic())):
            data=os.read(key.fileobj.fileno(),4096)
            assert data,bytes(log[-8000:])
            log.extend(data)
def command(text,marker):
    start=len(log);p.stdin.write(text.encode()+b'\r');p.stdin.flush()
    echo=text.encode()+b'\r\n';expect(echo,start)
    begin=log.index(echo,start)+len(echo)
    if marker:expect(marker,begin)
    expect(b'q9$ ',begin)
    output=bytes(log[begin:log.index(b'q9$ ',begin)])
    assert b'Exit status' not in output,output
    print('PASS '+text,flush=True)
    return output
try:
    expect(b'q9$ ')
    assert b'Q9 on Linux/kvm;' in log and b'Q9-OS/ARM64 q9sh ready' in log,bytes(log)
    print('PASS Q9/KVM boot',flush=True)
    command('version',b'Q9 ARM64 0.2')
    command('echo Pi-400-KVM',b'Pi-400-KVM\r\n')
    output=command('procs',b'Module & I/O')
    assert b'sysgo' in output and b'q9sh' in output,output
    output=command('date',None)
    assert re.fullmatch(rb'[A-Z][a-z]+ [0-9]{1,2}, [0-9]{4} [0-9]{2}:[0-9]{2}:[0-9]{2}\r\n',output),output
    command('probe memory',b'user memory PASS')
    command('probe signals',b'signal and wait PASS')
    command('probe scheduler',b'scheduler services PASS')
    start=len(log);p.stdin.write(b'halt\r');p.stdin.flush();expect(b'Shutting down.',start)
    assert p.wait(timeout=10)==0
    print('PASS Q9 hardware-accelerated boot, disk commands, memory, signals and scheduler',flush=True)
finally:
    if p.poll() is None:
        try:p.stdin.write(b'\x01x');p.stdin.flush();p.wait(timeout=5)
        except (OSError,subprocess.TimeoutExpired):p.terminate();p.wait(timeout=5)
    Path(opt.log).write_bytes(log);s.close()
