#!/usr/bin/env python3
"""Broken remote descriptors must roll back references and preserve the console."""
from pathlib import Path
import os
import selectors
import shutil
import struct
import subprocess
import sys
import time
root=Path(__file__).resolve().parents[1]
sys.path.insert(0, str(Path(__file__).resolve().parents[4] / 'tools'))
from q9build.module_format import seal
out=root/'build/remote-attachment-test'
subprocess.run(['sh',str(root/'build.sh'),str(out)],check=True,env={**os.environ,'Q9A_RESIDENT_COMMANDS':'q9sh,dump,mdir,echo,halt'})
elf=(out/'q9boot.elf').read_bytes(); dd=(out/'modules/dw0.mod').read_bytes()
rows=subprocess.check_output(['llvm-nm','-n',str(out/'q9boot.elf')],text=True).splitlines()
address=next(int(r.split()[0],16) for r in rows if len(r.split())==3 and r.split()[2]=='q9boot_file')
stream=(out/'q9boot').read_bytes()
assert stream.count(dd)==1
address+=stream.index(dd)
phoff=struct.unpack_from('<Q',elf,32)[0];step,count=struct.unpack_from('<HH',elf,54)
location=None
for i in range(count):
    p=phoff+i*step; kind=struct.unpack_from('<I',elf,p)[0]
    offset,base=struct.unpack_from('<QQ',elf,p+8); size=struct.unpack_from('<Q',elf,p+32)[0]
    if kind==1 and base<=address<base+size: location=offset+address-base;break
assert location is not None
fixtures={}
for name,offset,value in [('bad-port',88,0),('bad-timeout',148,0),('root-bounds',136,len(dd)),('bad-slots',152,33)]:
    m=bytearray(dd);struct.pack_into('<I',m,offset,value);fixtures[name]=seal(m)
for name,field in [('missing-manager',104),('missing-driver',108)]:
    m=bytearray(dd);p=struct.unpack_from('<I',m,field)[0];m[p]=ord('x');fixtures[name]=seal(m)
for name,module in fixtures.items():
    image=bytearray(elf);image[location:location+len(module)]=module
    path=out/(name+'.elf');path.write_bytes(image)
    process=subprocess.Popen([shutil.which('qemu-system-aarch64') or '/opt/homebrew/bin/qemu-system-aarch64',
        '-machine','virt,gic-version=2','-accel','tcg','-cpu','cortex-a72','-m','128M','-kernel',str(path),
        '-display','none','-monitor','none','-serial','stdio'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
    log=bytearray(); selector=selectors.DefaultSelector();selector.register(process.stdout,selectors.EVENT_READ)
    def expect(marker,start=0):
        deadline=time.monotonic()+10
        while marker not in log[start:]:
            if time.monotonic()>deadline:raise AssertionError((name,marker,bytes(log)))
            for key,_ in selector.select(.1):
                data=os.read(key.fd,4096)
                if not data:raise AssertionError((name,bytes(log)))
                log.extend(data)
    def command(text):
        start=len(log);process.stdin.write(text.encode()+b'\r');process.stdin.flush()
        expect(text.encode()+b'\r\n',start);p=log.index(text.encode()+b'\r\n',start)+len(text)+2
        expect(b'q9$ ',p);return bytes(log[p:log.index(b'q9$ ',p)])
    try:
        expect(b'q9$ ')
        # Retry once: failed attachment must not leave a registered half-device.
        for _ in range(2):assert b'unable to open' in command('dump /dd/empty')
        report=command('mdir -e')
        for component in (b'dw0',b'rfm',b'dwio'):
            row=next(line.split() for line in report.splitlines() if line.split() and line.split()[-1]==component)
            assert row[-2]==b'0',(name,component,row)
        assert b'alive' in command('echo alive')
        process.stdin.write(b'halt\r');process.stdin.flush();process.wait(timeout=5)
        print('PASS remote attachment rollback '+name)
    finally:
        if process.poll() is None:process.terminate();process.wait(timeout=5)
        selector.close();(out/(name+'.log')).write_bytes(log)
