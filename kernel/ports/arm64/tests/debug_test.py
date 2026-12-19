#!/usr/bin/env python3
"""Drive the installed debugger against real EL0 code and hardware debug traps."""
from pathlib import Path
import json
import os
import re
import selectors
import shutil
import socket
import subprocess
import sys
import tempfile
import time
root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root))
from system_image import install
out=root/'build'/('debug-identity-test' if os.environ.get('Q9A_MMU')=='identity' else 'debug-test');out.mkdir(parents=True,exist_ok=True)
env={**os.environ,'Q9A_DEBUG_TEST':'1','Q9A_BOARD':'virt','Q9A_BOOT_SOURCE':'memory'}
subprocess.run(['sh',str(root/'build.sh'),str(out)],check=True,env=env)
rows=subprocess.check_output(['llvm-nm','-n',str(out/'modules/debugloop.elf')],text=True).splitlines()
symbols={r.split()[2]:int(r.split()[0],16) for r in rows if len(r.split())==3}
server_binary=Path(os.environ.get('Q9A_DRIVEWIRE_SERVER',root.parents[3]/'DriveWire/swift/.build/release/drivewire-server'))
with tempfile.TemporaryDirectory(prefix='q9-debug-test-') as tmp:
    share=Path(tmp);install(out,share)
    for name in ('debugloop','debugguard','debugsleep','debugfp'):
        shutil.copyfile(out/'modules'/(name+'.mod'),share/'DD/CMDS'/name)
        (share/'DD/CMDS'/name).chmod(0o755)
    with socket.socket() as reservation:
        reservation.bind(('127.0.0.1',0));port=reservation.getsockname()[1]
    serverlog=(out/'server.log').open('wb')
    server=subprocess.Popen([str(server_binary),'--tcp-port',str(port),'--rfm-root',str(share)],stdout=serverlog,stderr=subprocess.STDOUT)
    qemu=None;log=bytearray();selector=selectors.DefaultSelector()
    try:
        deadline=time.monotonic()+10
        while True:
            if server.poll() is not None: raise AssertionError('DriveWire exited')
            try:
                with socket.create_connection(('127.0.0.1',port),timeout=.1): pass
                break
            except OSError:
                if time.monotonic()>deadline: raise
                time.sleep(.05)
        time.sleep(.1)
        qemu=subprocess.Popen([shutil.which('qemu-system-aarch64') or '/opt/homebrew/bin/qemu-system-aarch64',
            '-machine','virt,gic-version=2','-cpu','cortex-a72','-m','128M','-kernel',str(out/'q9boot.elf'),
            '-display','none','-monitor','none','-serial','stdio','-global','virtio-mmio.force-legacy=false',
            '-device','virtio-serial-device','-chardev',f'socket,id=dw,host=127.0.0.1,port={port}',
            '-device','virtconsole,chardev=dw'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
        selector.register(qemu.stdout,selectors.EVENT_READ)
        def expect(marker,start=0,timeout=10):
            end=time.monotonic()+timeout
            while marker not in log[start:]:
                assert time.monotonic()<end,(marker,bytes(log[-4000:]))
                for key,_ in selector.select(.1):
                    data=os.read(key.fd,4096)
                    assert data,bytes(log[-4000:])
                    log.extend(data)
        def command(text,prompt=b'debug> '):
            start=len(log);qemu.stdin.write(text.encode()+b'\r');qemu.stdin.flush()
            echoed=text.encode()+b'\r\n';expect(echoed,start)
            begin=log.index(echoed,start)+len(echoed);expect(prompt,begin)
            return bytes(log[begin:log.index(prompt,begin)])
        expect(b'q9$ ')
        guard=command('debugguard',b'q9$ ');assert b'debug guard PASS' in guard,guard
        launch=command('debug debugloop')
        assert b'Entry PC=' in launch,launch
        entry=int(re.search(rb'Entry PC=\$([0-9A-F]+)',launch)[1],16)
        image=entry-0x58
        loop=image+symbols['q9_debug_test_loop']
        value=command('r x28');data=int(re.search(rb'\$([0-9A-F]+)',value)[1],16)
        marker=data+symbols['q9_debug_marker']-symbols['__data_start']
        assert b' b ' in command('l entry 1')
        assert b'Step PC=' in command('t')
        pc=int(re.search(rb'\$([0-9A-F]+)',command('r pc'))[1],16)
        assert pc==entry+24,(hex(pc),hex(entry))
        command('r x9 $55');assert b'0000000000000055' in command('r x9')
        assert b'Error #000:225' in command('d $40200000 8')
        assert b'Error #000:225' in command('e entry ff')
        assert b'Error #000:225' in command('r pc $40200000')
        command(f'e ${marker:x} 2a')
        assert b' 2A' in command(f'd ${marker:x} 1')
        original=command('d entry 40')
        command(f'b ${loop:x}')
        assert command('d entry 40')==original
        first=command('g');assert b'Breakpoint PC=' in first,first
        assert int(re.search(rb'\$([0-9A-F]+)',command('r pc'))[1],16)==loop
        assert b'0000000000000000' in command('r x9')
        stepped=command('t');assert b'Step PC=' in stepped,stepped
        assert b'0000000000000001' in command('r x9')
        again=command('g');assert b'Breakpoint PC=' in again,again
        assert b'0000000000000001' in command('r x9')
        command('c')
        finished=command('g',b'q9$ ');assert b'Target exited status 42' in finished,finished
        # No breakpoint opcode or register edit may alter the shared module file.
        assert (share/'DD/CMDS/debugloop').read_bytes()==(out/'modules/debugloop.mod').read_bytes()
        sleep_rows=subprocess.check_output(['llvm-nm','-n',str(out/'modules/debugsleep.elf')],text=True).splitlines()
        sleep_symbols={r.split()[2]:int(r.split()[0],16) for r in sleep_rows if len(r.split())==3}
        sleeper=command('debug debugsleep')
        sleep_entry=int(re.search(rb'Entry PC=\$([0-9A-F]+)',sleeper)[1],16)
        svc=sleep_entry-0x58+sleep_symbols['q9_debug_test_svc']
        command(f'b ${svc:x}');assert b'Breakpoint' in command('g')
        blocked=command('t');assert b'Step' in blocked,blocked
        assert int(re.search(rb'\$([0-9A-F]+)',command('r pc'))[1],16)==svc+4
        assert b'0000000000000011' in command('r x9')
        command('t');assert b'0000000000000055' in command('r x9')
        command('c');assert b'exited status 7' in command('g',b'q9$ ')
        fp_rows=subprocess.check_output(['llvm-nm','-n',str(out/'modules/debugfp.elf')],text=True).splitlines()
        fp_symbols={r.split()[2]:int(r.split()[0],16) for r in fp_rows if len(r.split())==3}
        fp_launch=command('debug debugfp')
        fp_entry=int(re.search(rb'Entry PC=\$([0-9A-F]+)',fp_launch)[1],16)
        fp_stop=fp_entry-0x58+fp_symbols['q9_debug_fp_stop']
        command(f'b ${fp_stop:x}');assert b'Breakpoint' in command('g')
        assert b'Step' in command('t')
        command('c');assert b'exited status 7' in command('g',b'q9$ ')
        launch=command('debug fault');assert b'Entry PC=' in launch
        fault=command('g');assert b'Fault PC=' in fault and b'ESR=' in fault,fault
        assert b'Target terminated' in command('q',b'q9$ ')
        # A long-running program can be paused and resumed without text patching.
        command('debug spin')
        running=command('g');assert b'Running' in running,running
        assert b'Paused PC=' in command('p')
        assert b'x0 ' in command('r')
        command('q',b'q9$ ')
        qemu.stdin.write(b'halt\r');qemu.stdin.flush();assert qemu.wait(timeout=5)==0
        print('Debugger launch, registers, bounded memory/edit, hardware breakpoints, SIMD literal/private loads and state across stepping/SVC, continue, faults, pause and exit passed.')
    finally:
        if qemu and qemu.poll() is None:
            qemu.terminate()
            try:qemu.wait(timeout=3)
            except subprocess.TimeoutExpired:qemu.kill();qemu.wait()
        server.terminate();server.wait(timeout=5);serverlog.close();selector.close()
        (out/'serial.log').write_bytes(log)
