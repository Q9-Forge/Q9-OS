#!/usr/bin/env python3
"""Deterministic PL031 boot, OS-9000 clock services and shared date command."""
from pathlib import Path
from datetime import datetime, timezone
import json
import os
import re
import selectors
import shutil
import subprocess
import time

root=Path(__file__).resolve().parents[1]
out=root/'build/time-test'
out.mkdir(parents=True,exist_ok=True)
qemu=shutil.which('qemu-system-aarch64') or '/opt/homebrew/bin/qemu-system-aarch64'
for variant,rtc,compat,probe in [('normal','rtvirt',8,'time'),('manual','rtvirt',12,'time-unstarted'),('absent','',8,'time-no-rtc')]:
    build=out/variant;build.mkdir(exist_ok=True)
    config=json.loads((root/'init/default.json').read_text())
    config.update(rtc=rtc,compat=compat)
    init=build/'init.json';init.write_text(json.dumps(config))
    subprocess.run(['sh',str(root/'build.sh'),str(build)],check=True,
        env={**os.environ,'Q9A_RESIDENT_COMMANDS':'all','Q9A_INIT_CONFIG':str(init)})
    p=subprocess.Popen([qemu,'-machine','virt,gic-version=2','-cpu','cortex-a72','-m','128M',
        '-kernel',str(build/'q9boot.elf'),'-display','none','-monitor','none','-serial','stdio',
        '-rtc','base=2024-02-29T23:59:58,clock=vm'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
    poll=selectors.DefaultSelector();poll.register(p.stdout,selectors.EVENT_READ);log=bytearray()
    def expect(marker,start=0):
        deadline=time.monotonic()+15
        while marker not in log[start:]:
            assert time.monotonic()<deadline,bytes(log)
            for key,_ in poll.select(max(0,deadline-time.monotonic())):
                data=os.read(key.fileobj.fileno(),4096)
                assert data,bytes(log)
                log.extend(data)
    def command(text):
        start=len(log);p.stdin.write(text.encode()+b'\r');p.stdin.flush()
        echo=text.encode()+b'\r\n';expect(echo,start)
        begin=log.index(echo,start)+len(echo);expect(b'q9> ',begin)
        return bytes(log[begin:log.index(b'q9> ',begin)])
    try:
        expect(b'q9> ')
        if variant=='normal':
            value=command('date').decode().strip()
            parsed=datetime.strptime(value,'%B %d, %Y %H:%M:%S').replace(tzinfo=timezone.utc)
            assert 1709251198<=parsed.timestamp()<=1709251200,value
        else:
            assert command('date')==b'January 1, 1970 00:00:00\r\n'
        output=command('probe '+probe)
        assert output==b'time services PASS\r\n',output
        if variant=='normal':
            # Gregorian leap/century boundaries, signed-2038 boundary and u32 limit.
            for stamp in [1,951782400,1709251198,2147483648,4107542400,4294967295]:
                output=command('probe ts '+str(stamp))
                assert output==b'',(stamp,output)
                value=command('date').decode().strip()
                parsed=datetime.strptime(value,'%B %d, %Y %H:%M:%S').replace(tzinfo=timezone.utc)
                delta=(int(parsed.timestamp())-stamp)&0xffffffff
                assert delta<=2,(stamp,value)
            assert command('probe ts 951827696')==b'' # 2000-02-29 12:34:56
            assert command('date -m')==b'12:34:56\r\n'
            assert command('date -j')==b'Julian date: 2451604 time: 45296\r\n'
            assert b'Usage:   date' in command('date -?')
            assert b'cannot be combined' in command('date -m -j')
            assert b'unrecognized option' in command('date -x')
        start=len(log);p.stdin.write(b'halt\r');p.stdin.flush();expect(b'Shutting down.',start)
        assert p.wait(timeout=5)==0
        print('PASS RTC/time/date '+variant,flush=True)
    finally:
        if p.poll() is None:p.terminate();p.wait(timeout=5)
        poll.close();(build/'console.log').write_bytes(log)
