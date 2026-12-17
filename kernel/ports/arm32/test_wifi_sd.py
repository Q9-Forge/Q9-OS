"""Build an emulator-only reader, boot temporary FAT32 media with synthetic inputs."""
from pathlib import Path
import os
import re
import socket
import ipaddress
import subprocess
import sys
import tempfile
from test_hid import boot, expect, disk_image, first

here=Path(__file__).resolve().parent
repo=here.parents[2]
sys.path.insert(0,str(repo/'tools/image'))
import wifi_profile
import netcheck_peer
import update_tool

def run():
    with tempfile.TemporaryDirectory(dir='/tmp') as folder:
        work=Path(folder)
        env=dict(os.environ, Q9_ARM32_OUT=folder, Q9_DD_SUBDIR='ZERO',
                 Q9_WIFI_SD_PROFILE='1', Q9_TEST_USB_HOST='1', Q9_TEST_WIFI_SD='1',
                 Q9_WIFI_TEST='0', Q9_NETCHECK_SERIAL='1', Q9_USB_SERIAL_ID='04036001', MTOOLS_SKIP_CHECK='1')
        subprocess.run(['sh','build.sh'],cwd=here,env=env,check=True)
        assert not (work/'system.q9u').exists()
        root=work/'rootfs/DD'
        original=(work/'q9boot').read_bytes()
        subprocess.run(['sh','build.sh','network'],cwd=here,env=env,check=True)
        assert (work/'q9boot').read_bytes()==original
        assert {p.name for p in (root/'ZERO/MODULES').iterdir()}=={'netip','wifipi','sockman','sock'}
        assert {p.name for p in (root/'ZERO/CMDS').iterdir()}=={'ping','sntp','wget','netcheck','netget','ifconfig','netstat','tcpecho'}
        tools=env.get('Q9_TOOLS_ROOT','../../../../Q9-Tools')
        subprocess.run([sys.executable,'build_tools.py',folder,tools,'ident','echo'],
                       cwd=here,env=env,check=True)
        (root/'ZERO/CMDS/bsdtest').write_bytes((work/'bsdtest.mod').read_bytes())
        (root/'ZERO/CMDS/ptytest').write_bytes((work/'ptytest.mod').read_bytes())
        (root/'ZERO/CMDS/streamtest').write_bytes((work/'streamtest.mod').read_bytes())
        (root/'ZERO/CMDS/echo').write_bytes((work/'echo.mod').read_bytes())
        (root/'ZERO/CMDS/ident').write_bytes((work/'ident.mod').read_bytes())
        (root/'ZERO/q9boot').write_bytes(original)
        (root/'q9zero.img').touch()
        wifi_profile.create(root,b'IEEE',b'password')
        try:
            wifi_profile.create(root,b'IEEE',b'password')
        except FileExistsError:
            pass
        else:
            raise AssertionError('profile replaced')
        path=root/wifi_profile.RELATIVE
        raw=path.read_bytes()
        subprocess.run(['cc','-Iinclude','-fsanitize=address,undefined','-Wall','-Werror',
                        'tools/image/tests/bench_profile.c','-o',work/'parser'],cwd=repo,check=True)
        subprocess.run([work/'parser'],input=raw,check=True)
        disk=work/'sd.img'
        with disk.open('wb') as f:
            f.write(disk_image())
            f.truncate(4<<30)
        def mtool(cmd,*args):
            subprocess.run([cmd,'-i',f'{disk}@@{first*512}',*args],env=env,check=True)
        mtool('mcopy','-s',root/'ZERO',root/'Q9LOCAL','::/')
        # Exercise the optional command with the stock drivers and no
        # identity. No real TCP connections or RNG reads in this fixture.
        if os.getenv('Q9_TEST_SSH_DIR'):
            arm=Path(os.environ['Q9_TEST_SSH_DIR']).resolve()
            for name,directory in [('q9ssh','CMDS'),('rng','MODULES'),('bcmrng','MODULES')]:
                mtool('mcopy',arm/(name+'.mod'),'::/ZERO/'+directory+'/'+name)
            script=work/'procedure'
            script.write_bytes(b'echo starting\r')
            mtool('mcopy','-o',script,'::/ZERO/startup')
            def toggle(enable):
                def exercise(vm,execute):
                    initial=expect(vm,b'q9$ ')
                    if not enable and b'SSH service ready' not in initial:
                        expect(vm,b'SSH service ready')
                    for i in range(2):
                        vm.stdin.write(b'q9ssh '+(b'enable' if enable else b'disable')+b'\r')
                        vm.stdin.flush()
                        response=expect(vm,b'q9$ ')
                        assert b'ended with status' not in response
                        assert (b'SSH startup' in response)==(i==0)
                boot(work,exercise,snapshot=False)
                mtool('mcopy','-o','::/ZERO/startup',work/'checked')
                assert (work/'checked').read_bytes()==script.read_bytes()+(
                    b'q9ssh daemon &\r' if enable else b'')
            def clock_toggle(vm,execute):
                expect(vm,b'q9$ ')
                for action in (b'enable',b'enable',b'disable',b'disable'):
                    vm.stdin.write(b'sntp '+action+b'\r')
                    vm.stdin.flush()
                    assert b'SNTP startup '+action+b'd' in expect(vm,b'q9$ ')
            boot(work,clock_toggle,snapshot=False)
            mtool('mcopy','-o','::/ZERO/startup',work/'checked')
            assert (work/'checked').read_bytes()==script.read_bytes()
            toggle(True)
            # Drop the link after the first listener starts. Both workers
            # must leave stale paths and the parent must rebind after DHCP.
            path.write_bytes(wifi_profile.encode(b'DROP',b'password'))
            profile='::/'+wifi_profile.RELATIVE.as_posix()
            mtool('mcopy','-o',path,profile)
            def loss(vm,execute):
                expect(vm,b'SSH service ready')
                expect(vm,b'Synthetic link lost')
                reply=expect(vm,b'PASS synthetic reassociation',timeout=15)
                if b'PASS SSH listener SYN ACK' not in reply:
                    expect(vm,b'PASS SSH listener SYN ACK',timeout=15)
                vm.stdin.write(b'ping\r')
                vm.stdin.flush()
                assert b'Gateway reply' in expect(vm,b'q9$ ')
            boot(work,loss)
            path.write_bytes(raw)
            mtool('mcopy','-o',path,profile)
            toggle(False)
            print('PASS opt-in SSH startup across cold boot, idempotence and restoration')
        def internet(vm,execute):
            expect(vm,b'q9$ ')
            def command(line,marker):
                vm.stdin.write(line+b'\r')
                vm.stdin.flush()
                assert marker in expect(vm,b'q9$ ',timeout=15)
            command(b'ping alias.test',b'Host reply')
            command(b'ping ALIAS.test.',b'Host reply')
            print('PASS guest CNAME follow-up and cached repeat')
            command(b'sntp peer.test',b'UTC synchronized')
            command(b'ping peer.test',b'Host reply')
            command(b'ping 192.0.2.1',b'Host reply')
            command(b'ping 300.2.0.1',b'Host lookup failed')
            command(b'wget http://peer.test/file',b'Saved 5 bytes')
            command(b'wget http://peer.test/file',b'Cannot create')
            command(b'bsdtest',b'BSD sockets verified')
        boot(work,internet,snapshot=False)
        mtool('mcopy','::/ZERO/file',work/'download')
        assert (work/'download').read_bytes()==b'A\0B\r\n'
        print('PASS BSD client, listener, select, host ping and binary HTTP download')
        sys.path.insert(0,str(repo/'tools'))
        from q9build.module_format import seal
        old=bytearray((work/'kernel.mod').read_bytes())
        old[22:24]=(3).to_bytes(2,'little')
        previous=seal(old)+original[len(old):]
        (work/'previous').write_bytes(previous)
        mtool('mcopy','-o',work/'previous','::/ZERO/q9boot')
        mtool('mcopy',work/'previous','::/ZERO/q9boot.old')
        mtool('mdel','::/ZERO/CMDS/netget')
        def setup(vm,execute):
            assert b'ARM32 RAM q9boot' in expect(vm,b'q9$ ')
            for message in (b'Setup complete',b'Base already installed'):
                vm.stdin.write(b'netsetup\r')
                vm.stdin.flush()
                assert message in expect(vm,b'q9$ ')
        boot(work,setup,snapshot=False,loader='ram.elf')
        for name,data in [('q9boot',original),('q9boot.old',previous),
                          ('CMDS/netget',(work/'netget.mod').read_bytes()),
                          ('MODULES/netip',(work/'netip.mod').read_bytes()),
                          ('MODULES/wifipi',(work/'wifipi.mod').read_bytes())]:
            readback=work/('check-'+Path(name).name)
            mtool('mcopy','::/ZERO/'+name,readback)
            assert readback.read_bytes()==data
        print('PASS RAM setup, exact base, saved old bootfile, standalone command and repeat')
        # Migrate the older base that predates PKMAN, without copying
        # any of the temporary RAM-only programs into the SD bootfile.
        legacy=original
        for name in ('pkman','pkdvr','pty0','tty0','pty1','tty1'):
            legacy=legacy.replace((work/(name+'.mod')).read_bytes(),b'',1)
        assert len(legacy)<len(original)
        (work/'legacy').write_bytes(legacy)
        mtool('mcopy','-o',work/'legacy','::/ZERO/q9boot')
        missing=['MODULES/sockman','MODULES/sock','CMDS/ifconfig','CMDS/netstat','CMDS/tcpecho','CMDS/ping','CMDS/netcheck','CMDS/wget']
        for f in missing: mtool('mdel','::/ZERO/'+f)
        def upgrade(vm,execute):
            assert b'ARM32 RAM q9boot' in expect(vm,b'q9$ ')
            for _ in range(2):
                vm.stdin.write(b'socksetup\r')
                vm.stdin.flush()
                reply=expect(vm,b'q9$ ')
                assert b'Verified socket base' in reply,reply
        boot(work,upgrade,snapshot=False,loader='terminal.elf')
        for f in missing+['q9boot','q9boot.old']:
            path=work/('installed-'+Path(f).name)
            mtool('mcopy','::/ZERO/'+f,path)
            assert path.read_bytes()==(legacy if f=='q9boot.old' else (root/'ZERO'/f).read_bytes())
        print('PASS serial socket upgrade, legacy backup and repeat')
        def check(valid, missing=False, edition=1):
            def exercise(vm,execute):
                output=expect(vm,b'q9$ ')
                assert (b'check /dd/MODULES' in output)==missing, output
                assert b'FAIL synthetic' not in output
                assert (b'PASS synthetic station profile accepted' in output)==valid
                assert b'IEEE' not in output and b'password' not in output
                assert (b'netd ready' in output)==valid
                if valid:
                    vm.stdin.write(b'ident -m netip\r')
                    vm.stdin.flush()
                    info=expect(vm,b'q9$ ')
                    assert b'Good CRC' in info and b'Edition:         $%d #%d'%(edition,edition) in info,info
                    for number in (1,2):
                        vm.stdin.write(b'ping\r')
                        vm.stdin.flush()
                        assert b'Gateway reply #%d in ' % number in expect(vm,b'q9$ ')
                    for target in (b'peer.test',b'192.0.2.1'):
                        vm.stdin.write(b'netcheck '+target+b'\r')
                        vm.stdin.flush()
                        checks=expect(vm,b'q9$ ')
                        assert (b'DNS reply' in checks)==(target==b'peer.test')
                        assert b'UDP reply' in checks and b'TCP reply' in checks
                        assert b'Image CRC matched, 513 bytes' in checks
                    vm.stdin.write(b'netcheck peer.test\r')
                    vm.stdin.flush()
                    rejected=expect(vm,b'q9$ ')
                    assert b'Image check failed' in rejected and b'CRC matched' not in rejected
                    vm.stdin.write(b'ping\r')
                    vm.stdin.flush()
                    assert b'Gateway reply #' in expect(vm,b'q9$ ')
                else:
                    vm.stdin.write(b'netcheck peer.test\r')
                    vm.stdin.flush()
                    assert b'DNS failed' in expect(vm,b'q9$ ')
            boot(work,exercise)
        sender,adapter=socket.socketpair()
        with sender,adapter:
            def pairing(vm, execute):
                link=update_tool.Serial.__new__(update_tool.Serial)
                link.fd=sender.fileno()
                link.buffer=bytearray()
                client=netcheck_peer.pair(link,ipaddress.IPv4Address('192.0.2.1'),15)
                assert client==ipaddress.IPv4Address('192.0.2.2')
                assert b'Test peer configured' in expect(vm,b'q9$ ')
                vm.stdin.write(b'netcheck\r')
                vm.stdin.flush()
                assert b'Image CRC matched, 513 bytes' in expect(vm,b'q9$ ')
                print('PASS serial pairing and argument-free netcheck')
                for cmd,marker in [(b'ifconfig',b'enet0 mtu 480'),(b'netstat',b'255.255.255.0'),
                                   (b'netstat -s',b'Fast recovery')]:
                    vm.stdin.write(cmd+b'\r')
                    vm.stdin.flush()
                    reply=expect(vm,b'q9$ ')
                    assert marker in reply,reply
                print('PASS socket path, Q9-Tools ifconfig and netstat')
                vm.stdin.write(b'ptytest\r')
                vm.stdin.flush()
                reply=expect(vm,b'PTY verified')
                assert b"can't execute" not in reply
                assert b'\nSESSION0\r' in reply and b'\nSESSION1\r' in reply
                if not reply.endswith(b'q9$ '): expect(vm,b'q9$ ')
                print('PASS two SCF pseudo-terminal shells and exit')
                old=b'0'
                for _ in range(6):
                    vm.stdin.write(b'streamtest l'+old+b'\r')
                    vm.stdin.flush()
                    match=re.search(rb'opened ([0-9]+)',expect(vm,b'q9$ '))
                    assert match and match[1]!=old
                    old=match[1]
                vm.stdin.write(b'streamtest\r')
                vm.stdin.flush()
                response=expect(vm,b'q9$ ')
                assert b'sock path verified' in response and b'stream verified' in response,response
                print('PASS Q9 user TCP stream, process exit cleanup, 4096-byte echo and EOF')
                vm.stdin.write(b'tcpecho\r')
                vm.stdin.flush()
                reply=expect(vm,b'q9$ ')
                assert reply.count(b'Echoed 389 bytes')==2 and b'TCP echo complete' in reply,reply
                print('PASS SOCKMAN two accepted paths and byte-exact TCP echoes')
            boot(work,pairing,adapter=adapter)
        sender,adapter=socket.socketpair()
        with sender,adapter:
            def terminal(vm,execute):
                link=update_tool.Serial.__new__(update_tool.Serial)
                link.fd=sender.fileno()
                link.buffer=bytearray()
                netcheck_peer.pair(link,ipaddress.IPv4Address('192.0.2.1'),15,
                                   terminal_key=bytes([1])+bytes(31))
                assert b'Terminal paired' in expect(vm,b'q9$ ')
                vm.stdin.write(b'q9term\r')
                vm.stdin.flush()
                reply=expect(vm,b'q9$ ')
                for marker in (b'Rejected invalid terminal authenticator',b'Verified remote shell 0',
                               b'Verified remote shell 1',b'Terminal service closed'):
                    assert marker in reply,reply
                vm.stdin.write(b'q9term\r')
                vm.stdin.flush()
                assert b'pairing required' in expect(vm,b'q9$ ')
                print('PASS one-shot pairing, bad authenticator, two signed shell sessions')
            boot(work,terminal,adapter=adapter,loader='terminal.elf')
        check(True)
        module=root/'ZERO/MODULES/netip'
        changed=bytearray(module.read_bytes())
        changed[22:24]=(2).to_bytes(2,'little')
        module.write_bytes(seal(changed))
        dest='::/ZERO/MODULES/netip'
        mtool('mcopy','-o',module,dest)
        check(True,edition=2)
        # The mock serves the original edition. Exercise both rejected and
        # accepted installs, then cold-boot the resulting FAT media.
        candidate=netcheck_peer.load_module(work/'netip.mod','netip')
        def install(pin,valid):
            sender,adapter=socket.socketpair()
            with sender,adapter:
                def exercise(vm,execute):
                    link=update_tool.Serial.__new__(update_tool.Serial)
                    link.fd=sender.fileno()
                    link.buffer=bytearray()
                    netcheck_peer.pair(link,ipaddress.IPv4Address('192.0.2.1'),15,pin)
                    assert b'Module peer configured' in expect(vm,b'q9$ ')
                    def command(line):
                        vm.stdin.write(line+b'\r')
                        vm.stdin.flush()
                        return expect(vm,b'q9$ ')
                    assert b'Usage' in command(b'netget ../netip')
                    if valid:
                        assert b'Wrong or damaged' in command(b'netget wifipi')
                        assert b'SHA-256 verified' in command(b'netget netip')
                        assert b'Already installed' in command(b'netget netip')
                        assert b'Gateway reply' in command(b'ping')
                    else:
                        assert b'SHA-256 mismatch' in command(b'netget netip')
                boot(work,exercise,adapter=adapter,snapshot=False)
        install(candidate+b'x',False)
        mtool('mcopy',dest,work/'rejected')
        assert (work/'rejected').read_bytes()==module.read_bytes()
        install(candidate,True)
        mtool('mcopy',dest,work/'installed')
        mtool('mcopy',dest+'.old',work/'backup')
        assert (work/'installed').read_bytes()==candidate
        assert (work/'backup').read_bytes()==module.read_bytes()
        check(True)
        print('PASS pinned Wi-Fi module install, rejected digest and target, backup and cold boot')
        mtool('mcopy','::/ZERO/q9boot',work/'readback')
        assert (work/'readback').read_bytes()==original
        broken=work/'broken'
        broken.write_bytes(module.read_bytes()[:-1]+bytes([module.read_bytes()[-1]^1]))
        for wrong in (broken,root/'ZERO/MODULES/wifipi'):
            mtool('mcopy','-o',wrong,dest)
            check(False,True)
        mtool('mdel',dest)
        check(False,True)
        mtool('mcopy',module,dest)
        print('PASS netip replacement, unchanged bootfile, corrupt, wrong and missing module')
        target='::/'+wifi_profile.RELATIVE.as_posix()
        for bad in (raw[:-1],raw+b'x',raw[:-1]+bytes([raw[-1]^1])):
            path.write_bytes(bad)
            mtool('mcopy','-o',path,target)
            check(False)
        mtool('mdel',target)
        check(False)
        print('PASS two profile boots, short, oversized, damaged and removed profile')
if __name__=='__main__':
    run()
