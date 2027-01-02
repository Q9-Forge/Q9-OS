#!/usr/bin/env python3
"""Reconnect a detached native remote drive and read it through its alias."""
from pathlib import Path
import os
import selectors
import socket
import subprocess
import tempfile
import time

root = Path(__file__).resolve().parents[1]
server_path = os.environ['Q9A_DRIVEWIRE_SERVER']
out = root/'build/remote-reattach-test'
env = {**os.environ, 'Q9A_RESIDENT_COMMANDS': 'q9sh,iniz,deiniz,mdir,list,halt'}
subprocess.run(['sh',str(root/'build.sh'),str(out)],check=True,env=env)

with tempfile.TemporaryDirectory(prefix='q9-reattach-') as tmp:
    share = Path(tmp)
    (share/'DD').mkdir()
    (share/'DD/probe').write_bytes(b'Q9 remote readback\r')
    with socket.socket() as sock:
        sock.bind(('127.0.0.1',0))
        port = sock.getsockname()[1]
    with subprocess.Popen([server_path,'--bind','127.0.0.1','--tcp-port',str(port),
                           '--rfm-root',share],stdout=subprocess.DEVNULL) as server:
        try:
            for _ in range(30):
                try:
                    with socket.create_connection(('127.0.0.1',port),timeout=.2):
                        break
                except OSError:
                    time.sleep(.1)
            else:
                raise TimeoutError('DriveWire listener')
            cmd = ['qemu-system-aarch64','-M','virt,gic-version=2','-cpu','cortex-a72','-m','128M',
                   '-kernel',str(out/'q9boot.elf'),'-display','none','-monitor','none','-serial','stdio',
                   '-global','virtio-mmio.force-legacy=false','-device','virtio-serial-device',
                   '-chardev',f'socket,id=dw,host=127.0.0.1,port={port}','-device','virtconsole,chardev=dw']
            with subprocess.Popen(cmd,stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.STDOUT) as vm:
                selector = selectors.DefaultSelector()
                selector.register(vm.stdout,selectors.EVENT_READ)
                log = bytearray()
                def expect(marker,start=0):
                    deadline = time.monotonic()+15
                    while marker not in log[start:]:
                        left = deadline-time.monotonic()
                        if left<=0 or not selector.select(left):
                            raise TimeoutError(bytes(log))
                        data=os.read(vm.stdout.fileno(),4096)
                        if not data:
                            raise RuntimeError((vm.wait(),bytes(log)))
                        log.extend(data)
                def command(line):
                    start=len(log)
                    vm.stdin.write(line.encode()+b'\r')
                    vm.stdin.flush()
                    echo=line.encode()+b'\r\n'
                    expect(echo,start)
                    start=log.index(echo,start)+len(echo)
                    expect(b'q9$ ',start)
                    return bytes(log[start:log.index(b'q9$ ',start)])
                try:
                    expect(b'q9$ ')
                    for _ in range(2):
                        assert command('iniz dw0')==b''
                        assert b'Q9 remote readback' in command('list /dd/probe')
                        assert command('deiniz dw0')==b''
                        report=command('mdir -e')
                        for component in (b'dw0',b'rfm',b'dwio'):
                            row=next(line.split() for line in report.splitlines() if line.split() and line.split()[-1]==component)
                            assert row[-2]==b'0',(component,row)
                    print('PASS native remote I/O, detach, reattach, and module reference cleanup')
                finally:
                    (out/'console.log').write_bytes(log)
                    selector.close()
                    vm.terminate()
        finally:
            server.terminate()
