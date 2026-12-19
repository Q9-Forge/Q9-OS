#!/usr/bin/env python3
"""Disk module loading through QEMU and the real Swift DriveWire RFM server."""
import os
import json
import re
from pathlib import Path
import selectors
import shutil
import socket
import subprocess
import tempfile
import time
import struct
import sys
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parents[4] / 'tools'))
from q9build.module_format import seal
from system_image import install, DISK_COMMANDS

root = Path(__file__).resolve().parents[1]
server_binary = Path(os.environ.get('Q9A_DRIVEWIRE_SERVER', root.parents[3]/'DriveWire/swift/.build/release/drivewire-server'))
if not server_binary.is_file(): raise SystemExit('Build DriveWire/swift first or set Q9A_DRIVEWIRE_SERVER')
out = Path(os.environ.get('Q9A_LOAD_TEST_OUT',root/'build/module-loading-test')); out.mkdir(parents=True, exist_ok=True)
env={**os.environ,'Q9A_LOAD_TEST':'1','Q9A_RESIDENT_COMMANDS':'core'}
if os.environ.get('Q9A_IO_TEST_BUILD'):
    # Exercise privileged instruction fetch with the same protections as SD boot.
    env.setdefault('Q9A_MMU','identity')
if os.environ.get('Q9A_STICKY_IGNORE')=='1' or os.environ.get('Q9A_MODULE_FIXED')=='1':
    config=json.loads((root/'init/default.json').read_text())
    if os.environ.get('Q9A_STICKY_IGNORE')=='1': config['compat']|=1
    if os.environ.get('Q9A_MODULE_FIXED')=='1': config['compat']|=8
    config_path=out/'ignore-sticky.json';config_path.write_text(json.dumps(config))
    env['Q9A_INIT_CONFIG']=str(config_path)
subprocess.run(['sh',str(root/'build.sh'),str(out)],check=True,env=env)
with tempfile.TemporaryDirectory() as tmp:
    share = Path(tmp); (share/'DD').mkdir()
    (share/'DD/preserved.txt').write_bytes(b'preserve user files')
    install(out,share)
    assert (share/'DD/preserved.txt').read_bytes()==b'preserve user files'
    commands=share/'DD/CMDS'
    hello=(out/'modules/diskhello.mod').read_bytes()
    other=(out/'modules/diskother.mod').read_bytes()
    fixtures={'quoted name':hello,'diskhello':hello,'renamed':hello,'diskother':other,'bundle':hello+other}
    damaged=bytearray(hello); damaged[-1]^=1; fixtures['bad-crc']=bytes(damaged)
    damaged=bytearray(hello); damaged[0x56]^=1; fixtures['bad-parity']=bytes(damaged)
    damaged=bytearray(hello); struct.pack_into('<Q',damaged,0x68,0xa646); fixtures['old-abi']=seal(damaged)
    damaged=bytearray(hello); struct.pack_into('<Q',damaged,0x60,0); fixtures['wrong-arch']=seal(damaged)
    damaged=bytearray(hello); struct.pack_into('<I',damaged,struct.unpack_from('<I',damaged,0x34)[0],0x100000); fixtures['bad-data']=seal(damaged)
    fixtures['truncated']=hello[:-8]
    damaged=bytearray(other); damaged[-1]^=1; fixtures['valid-then-bad']=hello+damaged
    fixtures['oversized']=hello+bytes(0x200001-len(hello))
    def data_module(name):
        m=bytearray(88)+name.encode()+b'\0'
        m+=bytes((-(len(m)+4))%16+4)
        struct.pack_into('<HHI',m,0,0xff79,2,len(m))
        struct.pack_into('<I',m,12,88)
        struct.pack_into('<HHHH',m,16,0x555,0x0400,0x8000,1)
        return seal(m)
    fixtures['growth-a']=b''.join(data_module(f'growth{i:03d}') for i in range(96))
    fixtures['growth-b']=b''.join(data_module(f'expanded{i:03d}') for i in range(300))
    fixtures['directory-full']=b''.join(data_module(f'data{i:03d}') for i in range(50))
    fixtures['duplicate-group']=hello+hello
    fixtures['system-code']=(out/'modules/ioman.mod').read_bytes()
    fixtures['data-only']=data_module('diskdata')
    restricted=bytearray(data_module('restricted'));struct.pack_into('<H',restricted,16,0)
    fixtures['restricted']=seal(restricted)
    def sticky_program(source,name,sticky=True):
        m=bytearray(source);offset=struct.unpack_from('<I',m,12)[0]
        assert len(name)==9
        m[offset:offset+10]=name.encode()+b'\0'
        attrs=struct.unpack_from('<H',m,20)[0]
        struct.pack_into('<H',m,20,attrs|0x4000 if sticky else attrs&~0x4000)
        return seal(m)
    sticky=sticky_program(hello,'stickymod')
    sticky_aux=sticky_program(other,'stickyaux')
    fixtures['sticky-single']=sticky
    fixtures['sticky-pair']=sticky+sticky_aux
    fixtures['growth-b']+=data_module('growth000')+sticky_aux
    fixtures['sticky-mixed']=sticky+sticky_program(other,'stickyaux',False)
    sticky_data=bytearray(data_module('stickydata'));struct.pack_into('<H',sticky_data,20,0x4000)
    fixtures['sticky-data']=seal(sticky_data)
    fixtures['growth-b']+=fixtures['sticky-data']

    fixtures['halt']=(out/'modules/halt.mod').read_bytes()
    owned=bytearray((out/'modules/probe.mod').read_bytes())
    struct.pack_into('<I',owned,8,0x10002)
    name_offset=struct.unpack_from('<I',owned,12)[0]
    assert owned[name_offset:name_offset+6]==b'probe\0'
    owned[name_offset:name_offset+6]=b'owned\0'
    fixtures['owned']=seal(owned)
    alone=bytearray(owned)
    struct.pack_into('<I',alone,8,0)
    struct.pack_into('<H',alone,0x14,0)  # Nonreentrant: chain must unlink before relinking.
    alone[name_offset:name_offset+6]=b'alone\0'
    fixtures['alone']=seal(alone)
    large=bytearray(hello[:-4])+bytes(12288-len(hello))+bytes(4)
    struct.pack_into('<I',large,4,len(large));fixtures['multi-buffer']=seal(large)
    largest=bytearray(hello[:-4])+bytes(0x200000-len(hello))+bytes(4)
    struct.pack_into('<I',largest,4,len(largest));fixtures['largest']=seal(largest)
    pressure=bytearray(hello[:-4])+bytes(0x40000-len(hello))+bytes(4)
    struct.pack_into('<I',pressure,4,len(pressure));fixtures['pressure']=seal(pressure)
    for name,data in fixtures.items():
        (commands/name).write_bytes(data); (commands/name).chmod(0o755)
    (share/'DD/load-list').write_bytes(b'diskhello\rdiskother\r')
    (share/'DD/module-names').write_bytes(b'diskhello\rdiskother\r')
    (share/'DD/from-data').write_bytes(hello); (share/'DD/from-data').chmod(0o644)
    (commands/'not-executable').write_bytes(hello); (commands/'not-executable').chmod(0o644)
    with socket.socket() as reservation:
        reservation.bind(('127.0.0.1', 0)); port = reservation.getsockname()[1]
    serverlog = (out/'server.log').open('wb')
    server = subprocess.Popen([str(server_binary), '--tcp-port', str(port), '--rfm-root', str(share)], stdout=serverlog, stderr=subprocess.STDOUT)
    qemu = None
    log = bytearray()
    try:
        # Wait for listener, then let the probe disconnect retire before guest connects.
        deadline = time.monotonic()+10
        while True:
            if server.poll() is not None: raise AssertionError('DriveWire server exited')
            try:
                with socket.create_connection(('127.0.0.1', port), timeout=.1): pass
                break
            except OSError:
                if time.monotonic() > deadline: raise
                time.sleep(.05)
        time.sleep(.1)
        qemu = subprocess.Popen([shutil.which('qemu-system-aarch64') or '/opt/homebrew/bin/qemu-system-aarch64',
            '-machine', 'virt,gic-version=2', '-accel', 'tcg', '-cpu', 'cortex-a72', '-smp', '1', '-m', '128M',
            '-kernel', str(out/'q9boot.elf'), '-display', 'none', '-monitor', 'none', '-serial', 'stdio',
            '-global', 'virtio-mmio.force-legacy=false', '-device', 'virtio-serial-device',
            '-chardev', f'socket,id=dw,host=127.0.0.1,port={port}', '-device', 'virtconsole,chardev=dw'],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        selector = selectors.DefaultSelector(); selector.register(qemu.stdout, selectors.EVENT_READ)
        def expect(marker, start=0, timeout=15):
            end = time.monotonic()+timeout
            while marker not in log[start:]:
                if time.monotonic() > end: raise AssertionError((marker, bytes(log[-2000:])))
                for key, _ in selector.select(.1):
                    data = os.read(key.fd, 4096)
                    if not data: raise AssertionError(('QEMU exited', bytes(log)))
                    log.extend(data)
        def command(text):
            start = len(log); qemu.stdin.write(text.encode()+b'\r'); qemu.stdin.flush()
            expect(text.encode()+b'\r\n', start)
            pos = log.index(text.encode()+b'\r\n',start)+len(text)+2
            expect(b'q9$ ',pos)
            return bytes(log[pos:log.index(b'q9$ ',pos)])
        def background_pid(output):
            match=re.search(rb'(?m)^\+(\d+)\r?$',output)
            assert match,output
            return int(match[1])
        def confirm(text, answers):
            start=len(log); qemu.stdin.write(text.encode()+b'\r'); qemu.stdin.flush()
            echoed=text.encode()+b'\r\n'; expect(echoed,start)
            begin=log.index(echoed,start)+len(echoed); cursor=begin
            prompt=b'Delete, List, or Quit (d, l, or q) ? '
            for answer in answers:
                expect(prompt,cursor)
                cursor=log.index(prompt,cursor)+len(prompt)
                qemu.stdin.write(answer.encode()+b'\r');qemu.stdin.flush()
            expect(b'q9$ ',cursor)
            return bytes(log[begin:log.index(b'q9$ ',cursor)])
        def module_links():
            report=command('mdir -e')
            rows=[line.split() for line in report.splitlines()]
            return {row[-1]:int(row[-2]) for row in rows if len(row)==9 and re.fullmatch(rb'[0-9a-f]{16}',row[0])}
        expect(b'q9$ ')
        assert command('pwd -x')==b'/dw0/CMDS\r\n'
        if io_build := os.environ.get('Q9A_IO_TEST_BUILD'):
            # Use a Pi SD build with the null sink. QEMU needs no audio hardware.
            drivers = Path(io_build)/'modules'
            dest = share/'DD/MODULES'
            dest.mkdir()
            for name in ('sndfm', 'sndmix', 'sndnull', 'snd'):
                shutil.copyfile(drivers/(name+'.mod'),dest/name)
            shutil.copyfile(drivers/'play.mod',commands/'play')
            (commands/'play').chmod(0o755)
            assert b'221' in command('play')
            damaged = bytearray((dest/'sndfm').read_bytes())
            damaged[0x60] ^= 1
            (dest/'badfm').write_bytes(seal(damaged))
            assert command('load -d /dd/MODULES/badfm')
            assert b'sndfm' not in module_links()
            for name in ('sndfm', 'sndmix', 'sndnull', 'snd'):
                assert command('load -d /dd/MODULES/'+name)==b''
            assert command('play')==b''
            assert re.search(rb'/snd\s+sndnull\s+sndfm', command('devs'))
            for name in ('snd', 'sndnull', 'sndmix', 'sndfm'):
                assert command('unlink '+name)==b''
            assert command('play')==b''
            print('PASS disk sound manager, mixer, null sink, descriptor and active device links')
            sys.exit(0)
        if os.environ.get('Q9A_MODULE_FIXED')=='1':
            assert b'Error #000:206' in command('load growth-a')
            assert not any(name.startswith(b'growth') for name in module_links())
            qemu.stdin.write(b'halt\r');qemu.stdin.flush();qemu.wait(timeout=5)
            print('PASS B_EXPTBL prevents module-table growth without partial insertion')
            raise SystemExit(0)
        # Sticky zero-link residency, forced retirement and indivisible group pressure.
        ignore_sticky=os.environ.get('Q9A_STICKY_IGNORE')=='1'
        assert b'diskhello: cache' in command('sticky-single cache')
        assert command('load -s diskhello')==b''
        assert module_links()[b'diskhello']==1
        rows=[row.split() for row in command('mdir -e').splitlines()]
        assert any(len(row)==9 and row[-1]==b'diskhello' and int(row[5],16)&0x4000 for row in rows)
        assert (commands/'diskhello').read_bytes()==hello
        assert command('unlink diskhello')==b''
        if ignore_sticky:
            assert b'diskhello' not in module_links()
        else:
            assert module_links()[b'diskhello']==0
            assert b'diskhello: sticky-option' in command('diskhello sticky-option')
            assert command('unlink diskhello')==b''
            assert b'diskhello' not in module_links()
            assert command('load -s -l bundle')==b'bundle\r\n'
            assert command('unlink diskhello')==b''
            assert command('unlink diskhello')==b''
            assert module_links()[b'diskhello']==-1 and module_links()[b'diskother']==0
            assert command('unlink diskother')==b''
            assert not {b'diskhello',b'diskother'}.intersection(module_links())
        if ignore_sticky:
            assert b'stickymod' not in module_links()
        else:
            assert module_links()[b'stickymod']==0
            assert b'diskhello: resident' in command('stickymod resident')
            assert command('unlink stickymod')==b''
            assert b'stickymod' not in module_links()
            assert command('load -l sticky-data')==b'sticky-data\r\n'
            assert command('unlink stickydata')==b''
            assert module_links()[b'stickydata']==0
            assert command('unlink stickydata')==b''
            assert b'stickydata' not in module_links()
            assert command('load -l sticky-pair')==b'sticky-pair\r\n'
            assert command('unlink stickymod')==b''
            assert module_links()[b'stickymod']==module_links()[b'stickyaux']==0
            assert command('unlink stickymod')==b''
            assert module_links()[b'stickymod']==-1
            assert command('link stickymod')==b''
            assert module_links()[b'stickymod']==0
            assert command('unlink stickymod')==b''
            assert module_links()[b'stickymod']==-1
            assert command('unlink stickyaux')==b''
            assert not {b'stickymod',b'stickyaux'}.intersection(module_links())
            assert b'diskhello: pressure' in command('sticky-single pressure')
            result=command('probe sticky-pressure')
            assert b'sticky pressure PASS' in result and b'Exit status' not in result,result
            assert b'stickymod' not in module_links()
            result=command('probe sticky-unlink')
            assert b'sticky address unlink PASS' in result and b'Exit status' not in result,result
            assert b'diskhello: directory' in command('sticky-single directory')
            # mdir and load are both transient disk commands; exceed the table
            # by one rather than merely filling it after mdir exits.
            count=65-len(module_links())
            pressure=commands/'sticky-dir-pressure'
            pressure.write_bytes(b''.join(data_module(f'pressure{i:03d}') for i in range(count)))
            pressure.chmod(0o755)
            assert command('load -l sticky-dir-pressure')==b'sticky-dir-pressure\r\n'
            assert b'stickymod' not in module_links()
            assert command('unlink pressure000')==b''
            assert command('load -l sticky-mixed')==b'sticky-mixed\r\n'
            assert command('link stickyaux')==b''
            assert command('unlink stickymod')==b''
            assert command('unlink stickymod')==b''
            assert module_links()[b'stickymod']==-1 and module_links()[b'stickyaux']==1
            result=command('probe sticky-pressure')
            assert b'sticky pressure PASS' in result and b'Exit status' not in result,result
            assert module_links()[b'stickymod']==-1 and module_links()[b'stickyaux']==1
            assert command('unlink stickyaux')==b''
            assert not {b'stickymod',b'stickyaux'}.intersection(module_links())
        if os.environ.get('Q9A_STICKY_ONLY')=='1':
            qemu.stdin.write(b'halt\r');qemu.stdin.flush();qemu.wait(timeout=5)
            print('PASS sticky module residency/reclaim; B_GHOST='+str(ignore_sticky))
            raise SystemExit(0)

        initial=command('mdir -e')
        names={row.split()[-1].decode() for row in initial.splitlines() if len(row.split())==9}
        # Both the reporting command and its parent shell hold live references.
        assert names.intersection(DISK_COMMANDS)=={'mdir','q9sh'},initial
        assert re.fullmatch(rb'[A-Z][a-z]+ [0-9]{1,2}, [0-9]{4} [0-9]{2}:[0-9]{2}:[0-9]{2}\r\n',command('date'))
        (commands/'load').rename(commands/'load-hidden')
        assert b"can't execute" in command('load diskhello')
        assert b'diskhello' not in command('mdir -e')
        (commands/'load-hidden').rename(commands/'load')
        for utility in ('link','unlink'):
            (commands/utility).rename(commands/(utility+'-hidden'))
            assert b"can't execute" in command(utility+' diskhello')
            (commands/(utility+'-hidden')).rename(commands/utility)
            assert b'Usage:' in command(utility+' -?')
            assert utility.encode() not in module_links()
            assert b'missing module names' in command(utility)
            assert b'unrecognized option' in command(utility+' -x')
            assert b'unable to open' in command(utility+' -z=/dd/no-module-list')
        assert b"can't link" in command('link diskhello')
        assert b'Usage:   load' in command('load -?')
        assert b'load' not in {row.split()[-1] for row in command('mdir -e').splitlines() if len(row.split())==9}
        assert b'Q9 ARM64 0.2' in command('version')
        assert b'disk commands active' in command('echo disk commands active')
        assert b'CMDS' in command('dir /dd')
        assert b'Header for:      echo' in command('ident /dd/CMDS/echo')
        assert b'echo' not in {row.split()[-1] for row in command('mdir -e').splitlines() if len(row.split())==9}
        assert b'shell:' in command('help')
        command('exit')
        assert command('pwd -x')==b'/dw0/CMDS\r\n'
        launched=command('sleep -s 20 &')
        sleeper=background_pid(launched)
        assert b'sleep' in {row.split()[-1] for row in command('mdir -e').splitlines() if len(row.split())==9}
        command(f'kill {sleeper}');command('wait')
        assert b'sleep' not in {row.split()[-1] for row in command('mdir -e').splitlines() if len(row.split())==9}
        assert b'diskhello' not in command('mdir -e')
        result=command('probe file-creation')
        assert b'file creation PASS' in result,result
        assert b'Exit status' not in result,result
        import stat
        assert stat.S_IMODE((share/'DD/native-dir').stat().st_mode)==0o754
        assert stat.S_IMODE((share/'DD/sized-file').stat().st_mode)==0o645
        assert (share/'DD/sized-file').stat().st_size==8193
        assert (share/'DD/size-ignored').stat().st_size==0
        assert (share/'DD/change-size').read_bytes()==bytes(5)+b'end'
        assert stat.S_IMODE((share/'DD/change-size').stat().st_mode)==0o640
        assert (commands/'exec-dir').is_dir() and (share/'DD/data-dir').is_dir()
        assert not (share/'DD/no-parent').exists()
        assert not (share/'DD/invalid-permissions').exists()
        assert command('makdir utility-dir')==b''
        assert command('makdir utility-dir')==b''
        assert command('makdir -p parents/a/b')==b''
        assert command('makdir "quoted folder"')==b''
        assert (share/'DD/quoted folder').is_dir()
        assert b'file already exists' in command('makdir size-ignored')
        assert (share/'DD/parents/a/b').is_dir()
        assert b"can't create directory" in command('makdir absent-parent/child')
        assert not (share/'DD/absent-parent').exists()
        assert command('makdir -x utility-exec')==b''
        assert command('makdir -x utility-exec')==b''
        assert (commands/'utility-exec').is_dir()
        (share/'DD/mkdir-list').write_bytes(b'list-one\rlist-two\r')
        assert command('makdir -z=/dd/mkdir-list')==b''
        assert command('/dd/CMDS/echo -n stdin-dir >/dd/mkdir-stdin')==b''
        assert command('makdir -z </dd/mkdir-stdin')==b''
        assert (share/'DD/stdin-dir').is_dir()
        assert b'Usage:' in command('makdir -?')
        assert b'makdir' not in module_links()
        empty=share/'DD/delete-empty'; empty.mkdir()
        assert b'unable to delete' in command('del delete-empty')
        assert empty.is_dir()
        assert b'Error #000:214' in command('deldir /dd')
        assert b'Error #000:214' in command('deldir /dd/native-dir/..')
        assert b'unable to remove' in command('deldir size-ignored')
        assert b'unable to open' in command('deldir -z=/dd/no-such-list')
        assert b'Usage:' in command('deldir -?')
        (share/'DD/too-long-list').write_bytes(b'/dd/'+b'a'*300+b'\rdelete-empty\r')
        assert b'directory list name too long' in command('deldir -z=/dd/too-long-list')
        assert empty.is_dir()
        assert b'Removed directory' not in confirm('deldir delete-empty',['q'])
        assert empty.is_dir()
        assert b'Removed directory: delete-empty' in confirm('deldir delete-empty',['d'])
        assert not empty.exists()
        tree=share/'DD/delete-tree';(tree/'sub').mkdir(parents=True)
        (tree/'sub/file').write_bytes(b'delete me');(tree/'top').write_bytes(b'top')
        (tree/'.hidden').write_bytes(b'hidden')
        saved=share/'DD/saved-outside';saved.mkdir();(saved/'keep').write_bytes(b'keep')
        if os.name!='nt':
            (tree/'link').symlink_to(saved,target_is_directory=True)
            (share/'DD/root-link').symlink_to(saved,target_is_directory=True)
            assert b'Error #000:214' in command('deldir root-link')
            assert (share/'DD/root-link').is_symlink()
            assert command('del root-link')==b''
        listed=confirm('deldir delete-tree',['l','q'])
        assert b'sub/' in listed and b'top' in listed and (tree/'sub/file').is_file()
        assert b'Removed directory: delete-tree' in confirm('deldir delete-tree',['d'])
        assert not tree.exists() and (saved/'keep').read_bytes()==b'keep'
        for name in ('one-dir','two-dir','list-dir','stdin-dir','eof-dir'):
            (share/'DD'/name).mkdir(exist_ok=True)
        assert b'Removed directory' not in confirm('deldir one-dir two-dir',['q'])
        assert (share/'DD/one-dir').is_dir() and (share/'DD/two-dir').is_dir()
        assert confirm('deldir one-dir two-dir',['d','d']).count(b'Removed directory:')==2
        (share/'DD/directory-list').write_bytes(b'list-dir\r')
        assert b'Removed directory: list-dir' in confirm('deldir -z=/dd/directory-list',['d'])
        (share/'DD/directory-input').write_bytes(b'stdin-dir\rd\r')
        assert b'Removed directory: stdin-dir' in command('deldir -z </dd/directory-input')
        (share/'DD/no-answers').write_bytes(b'')
        assert b'Removed directory' not in command('deldir eof-dir </dd/no-answers')
        assert (share/'DD/eof-dir').is_dir()
        (commands/'exec-delete').mkdir()
        assert b'Removed directory: exec-delete' in confirm('deldir -x exec-delete',['d'])
        assert not (commands/'exec-delete').exists()
        limited=share/'DD/long-entry';limited.mkdir()
        (limited/('a'*29)).write_bytes(b'short');(limited/('a'*30)).write_bytes(b'long')
        assert b'Error #000:225' in confirm('deldir long-entry',['d'])
        assert (limited/('a'*29)).read_bytes()==b'short' and (limited/('a'*30)).read_bytes()==b'long'
        unicode_tree=share/'DD/unicode-entry';unicode_tree.mkdir()
        (unicode_tree/'é').write_bytes(b'unicode')
        assert b'Error #000:225' in confirm('deldir unicode-entry',['d'])
        assert (unicode_tree/'é').read_bytes()==b'unicode'
        deep=share/'DD/deep';leaf=deep
        for i in range(25): leaf=leaf/'a'
        leaf.mkdir(parents=True);(leaf/'keep').write_bytes(b'deep')
        assert b'Error #000:225' in confirm('deldir deep',['d'])
        assert (leaf/'keep').read_bytes()==b'deep'
        opened=share/'DD/open-tree';opened.mkdir();(opened/'protected').write_bytes(b'open')
        start=len(log);launched=command('probe deldir-open &')
        child=background_pid(launched);expect(b'deldir open ready',start)
        assert b'Error #000:253' in confirm('deldir open-tree',['d'])
        assert (opened/'protected').read_bytes()==b'open'
        command(f'kill {child}');command('wait')
        assert b'Removed directory: open-tree' in confirm('deldir open-tree',['d'])
        assert not opened.exists()
        assert b'deldir' not in module_links()
        result=command('probe memory')
        assert b'user memory PASS' in result,result
        assert b'Exit status' not in result,result
        result=command('probe process')
        assert b'process services PASS' in result, result
        assert re.search(rb'\b1\.2\s+129\b',result),result
        assert b'Exit status' not in result, result
        assert command('load restricted')==b''
        assert b'module permissions PASS' in command('probe links-denied')
        assert module_links()[b'restricted']==1
        assert command('unlink restricted')==b''
        assert b'restricted' not in module_links()
        # Explicit load/link references survive every process termination path.
        for mode in ('normal','user','chain','fault'):
            result=command('probe links-'+mode)
            if mode=='fault': assert b'process fault' in result,result
            else: assert b'Exit status' not in result,result
            assert module_links()[b'diskhello']==(2 if mode=='user' else 1)
            if mode=='user':
                assert b'non-root unlink PASS' in command('probe links-unlink-user')
                assert module_links()[b'diskhello']==1
                assert command('unlink diskhello')==b''
            else: assert command('unlink diskhello')==b''
            assert b'diskhello' not in module_links()
        assert b'probe' not in module_links()
        assert b'Exit status' not in command('probe links-self')
        assert module_links()[b'probe']==1  # primary released, explicit self-link kept
        assert command('unlink probe')==b''
        assert b'probe' not in module_links()
        start=len(log)
        launched=command('probe links-kill &')
        child=background_pid(launched);expect(b'explicit link ready',start)
        assert module_links()[b'diskhello']==1
        command(f'kill {child}');command('wait')
        assert b'probe' not in module_links() and module_links()[b'diskhello']==1
        assert command('unlink diskhello')==b''
        assert b'diskhello' not in module_links()
        # Release a live child's explicit reference, then reuse its module slot.
        # Its subsequent death must not consume a reference to the new module.
        start=len(log)
        launched=command('probe links-kill &')
        child=background_pid(launched);expect(b'explicit link ready',start)
        assert command('unlink diskhello')==b''
        assert b'diskhello' not in module_links()
        assert command('load diskother')==b''
        command(f'kill {child}');command('wait')
        assert b'probe' not in module_links() and module_links()[b'diskother']==1
        assert command('unlink diskother')==b''
        assert b'diskother' not in module_links()
        result=command('probe loader')
        assert b'module loader PASS' in result, result
        assert b'Exit status' not in result, result
        assert (share/'DD/linked-header').read_bytes()==bytes.fromhex('79ff0200')
        for name in ['diskhello','diskother']:
            assert name.encode() not in command('mdir -e')
        assert b'diskhello: automatic' in command('diskhello automatic')
        assert b'diskhello: chunked' in command('multi-buffer chunked')
        assert b'diskhello: largest' in command('largest largest')
        assert b'diskhello' not in command('mdir -e')
        assert b'diskhello: alias' in command('renamed alias')
        assert b'diskhello: explicit' in command('/dd/CMDS/renamed explicit')
        assert b"can't execute" in command('not-executable')
        assert command('load diskhello')==b''
        assert module_links()[b'diskhello']==1
        assert command('link diskhello')==b''
        assert command('link DISKHELLO')==b''
        assert module_links()[b'diskhello']==3
        command('exit')
        assert module_links()[b'diskhello']==3
        assert command('unlink diskhello diskhello')==b''
        assert module_links()[b'diskhello']==1
        resident=command('mdir -e')
        assert b'diskhello' in resident
        assert b'diskhello: resident' in command('diskhello resident')
        assert command('unlink diskhello')==b''
        assert b'diskhello' not in command('mdir -e')
        assert b'Error #000:209' in command('unlink kernel')
        assert b'Error #000:209' in command('unlink q9sh')
        assert b'Error #000:221' in command('unlink absent-module')
        assert b'Error #000:221' in command('link absent-module')
        assert b'Error #000:216' in command('chd /dd/absent-directory')
        assert b'Error #000:216' in command('dir /dd/absent-directory')
        # A child's primary link keeps the code alive when the shell unlinks it.
        assert command('load diskhello')==b''
        launched=command('diskhello sleep &')
        child=background_pid(launched)
        assert command('unlink diskhello')==b''
        assert b'diskhello' in command('mdir -e')
        command(f'kill {child}'); command('wait')
        assert b'diskhello' not in command('mdir -e')
        # Load a group, leave an unlinked member visible, then release it atomically.
        assert command('load bundle')==b''
        assert b'diskother' in command('mdir -e')
        assert command('unlink diskhello')==b''
        assert b'diskother' not in command('mdir -e')
        assert command('load data-only')==b''
        assert b'diskdata' in command('mdir -e')
        assert command('unlink diskdata')==b''
        assert command('load "quoted name"')==b''
        assert command('unlink diskhello')==b''
        result=command('load -z=/dd/load-list')
        assert result==b'',result
        assert command('unlink diskhello')==b'' and command('unlink diskother')==b''
        assert b'missing module file names' in command('load')
        assert b'memory colors are not supported' in command('load -c=SYSRAM diskhello')
        assert b'Error #000:232' in command('load bad-crc')
        assert b'diskhello' not in command('mdir -e')
        result=command('load -i bad-crc diskhello')
        assert b'Error #000:232' in result,result
        assert command('unlink diskhello')==b''
        assert command('load -l diskhello')==b'diskhello\r\n'
        command('exit')
        assert b'diskhello' in command('mdir -e')
        assert command('unlink diskhello')==b''
        assert command('load -d from-data')==b''
        assert command('unlink diskhello')==b''
        assert command('load -d=/dd/CMDS diskhello')==b''
        assert command('unlink diskhello')==b''
        result=command('load diskhello diskother')
        assert result==b'',result
        assert command('unlink diskhello')==b'' and command('unlink diskother')==b''
        assert b'load' not in module_links()
        assert command('load -l diskhello diskother')==b'diskhello\r\ndiskother\r\n'
        assert command('link -z=/dd/module-names')==b''
        assert module_links()[b'diskhello']==2 and module_links()[b'diskother']==2
        assert command('unlink -z </dd/module-names')==b''
        assert module_links()[b'diskhello']==1 and module_links()[b'diskother']==1
        assert b'forced module removal is not supported' in command('unlink -f diskhello')
        assert module_links()[b'diskhello']==1
        assert command('unlink -z=/dd/module-names')==b''
        assert b'diskhello' not in module_links() and b'diskother' not in module_links()
        assert command('link link')==b''
        assert module_links()[b'link']==1
        assert command('unlink link')==b''
        assert b'link' not in module_links()
        assert command('load -l unlink')==b'unlink\r\n'
        assert command('unlink unlink')==b''
        assert b'unlink' not in module_links()
        assert not {b'load',b'link',b'unlink'}.intersection(module_links())

        # Expand across 64, 128 and 256 entries while references and a sticky debit survive.
        assert command('load -l growth-a')==b'growth-a\r\n'
        assert command('load -s -l sticky-pair')==b'sticky-pair\r\n'
        assert command('unlink stickymod')==b'' and command('unlink stickymod')==b''
        assert command('link stickyaux')==b''
        assert command('load -l sticky-data')==b'sticky-data\r\n'
        assert command('unlink stickydata')==b''
        result=command('probe module-growth')
        assert b'module growth PASS' in result and b'Exit status' not in result,result
        grown=module_links()
        assert (share/'DD/growth-header').read_bytes()[:2]==b'\x79\xff'
        assert len(grown)>400 and grown[b'growth000']==2 and grown[b'expanded299']==1
        assert grown[b'stickymod']==-1 and grown[b'stickyaux']==1 and grown[b'stickydata']==0
        assert b'expanded299' in command('mdir -u')
        assert command('link expanded299')==b''
        assert module_links()[b'expanded299']==2
        assert command('unlink expanded299 expanded299')==b''
        assert command('unlink stickyaux')==b'' and command('unlink stickyaux')==b''
        assert command('unlink stickydata')==b''
        assert command('unlink growth000')==b'' and command('unlink growth000')==b''
        assert command('unlink expanded000')==b''
        assert b'sticky pressure PASS' in command('probe sticky-pressure')
        cleaned=module_links()
        assert not any(name.startswith((b'growth',b'expanded',b'sticky')) for name in cleaned)
        assert b'process services PASS' in command('probe process')

        assert b'halt' not in module_links()
        assert command('load -l halt')==b'halt\r\n'
        assert module_links()[b'halt']==1
        assert command('unlink halt')==b''
        assert b'halt' not in module_links()
        assert b'Error #000:221' in command('link halt')
        assert command('load -l version')==b'version\r\n'
        assert command('load -l fault')==b'fault\r\n'
        assert command('link fault')==b''
        assert module_links()[b'fault']==2
        assert command('unlink fault')==b''
        assert command('unlink fault')==b''
        assert b'fault' not in module_links()
        assert command('link version')==b''
        assert module_links()[b'version']==2
        assert command('unlink version')==b''
        assert module_links()[b'version']==1
        assert command('unlink version')==b''
        assert b'version' not in module_links()
        # An active disk program cannot lose its primary reference.
        launched=command('spin &')
        spinner=background_pid(launched)
        assert b'Error #000:209' in command('unlink spin')
        assert module_links()[b'spin']==1
        command(f'kill {spinner}');command('wait')
        assert b'Error #000:221' in command('unlink spin')
        assert b'spin' not in module_links()
        # Reload halt from the fixture disk so shutdown remains available offline.
        assert command('load -l halt')==b'halt\r\n'
        server.terminate(); server.wait(timeout=5)
        assert b"can't execute" in command('diskhello offline')
        assert b'shell:' in command('help')
        qemu.stdin.write(b'halt\r'); qemu.stdin.flush(); qemu.wait(timeout=5)
        print('PASS expandable module tables (>400 entries), sticky references/reclaim, typed directory deletion/deldir, file creation/makdir, user memory and process services, disk lookup, native ABI validation, global explicit links across exit/Chain/fault/kill and slot reuse, links/groups, private data, rollback, cleanup and offline recovery')
    finally:
        if qemu and qemu.poll() is None: qemu.terminate(); qemu.wait(timeout=5)
        if server.poll() is None: server.terminate(); server.wait(timeout=5)
        serverlog.close(); (out/'console.log').write_bytes(log)
