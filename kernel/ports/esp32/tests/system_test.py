"""Boot the Q9 kernel, then exercise real command modules through q9sh/UART0."""
import argparse
import sys,os,re,socket,subprocess,tempfile,time
from pathlib import Path
from boot_inventory import check_boot_inventory
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT.parents[2]/'tools/image/common'))
from path_checks import check_paths
from resident_integrity import resident_snapshot, assert_resident_unchanged
# q9sh has a built-in echo without options that ends lines with CR only; the checks of options,
# stdin, file contents and module reuse name the Q9-Tools command (CR LF) explicitly.
ECHO='/dd/CMDS/echo'
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--integrity-only', action='store_true',
                    help='check module CRCs around process, pipe and RBF operations')
args=parser.parse_args()
with tempfile.TemporaryDirectory(prefix='q9esp-',dir='/tmp') as temp:
 path=temp+'/uart';log=bytearray()
 with (ROOT/'build/qemu.log').open('wb') as output:
  process=subprocess.Popen([os.environ.get('Q9E_QEMU','qemu-system-xtensa'),'-M','esp32','-display','none','-monitor','none','-chardev',f'socket,id=uart,path={path},server=on,wait=on','-serial','chardev:uart','-drive',f'file={ROOT}/build/q9esp32-flash.bin,if=mtd,format=raw,snapshot=on'],stdout=output,stderr=subprocess.STDOUT)
  try:
   with socket.socket(socket.AF_UNIX) as uart:
    deadline=time.monotonic()+10
    while True:
     try: uart.connect(path);break
     except (FileNotFoundError,ConnectionRefusedError):
      if time.monotonic()>deadline:raise RuntimeError('QEMU did not start')
      time.sleep(.02)
    uart.settimeout(.2)
    def prompt(command=None,success=True):
     if command is not None:uart.sendall(command.encode()+b'\r')
     result=bytearray();deadline=time.monotonic()+15
     while b'q9$ ' not in result:
      if time.monotonic()>deadline:raise AssertionError(result.decode(errors='replace'))
      try:chunk=uart.recv(4096)
      except socket.timeout:continue
      if not chunk:raise RuntimeError('UART closed')
      result.extend(chunk);log.extend(chunk)
     text=result.decode(errors='replace');print(text)
     assert 'PANIC' not in text and not re.search(r'\bfault\b',text,re.IGNORECASE),text
     assert 'Q9X: kernel stack of process' not in text,text
     if success and command != 'porttest': assert 'ended with status' not in text,text
     return text
    boot=prompt();assert 'Q9-OS/ESP32' in boot
    command=lambda text: prompt(text).encode()
    module_before=resident_snapshot(command,transient_mdir=True)
    if args.integrity_only:
     workload=prompt('porttest')
     assert 'PREEMPT_WAIT_OK' in workload, workload
     assert 'DIRECTORY_ORDER_OK' in workload, workload
     assert '\nCRC_PIPE_OK\n' in prompt('echo CRC_PIPE_OK | '+ECHO+' -z').replace('\r','')
     prompt(ECHO+' CRC_RBF_OK >/dd/crctest')
     assert 'CRC_RBF_OK' in prompt('list /dd/crctest')
     prompt('del /dd/crctest')
     after=resident_snapshot(command,transient_mdir=True)
     assert_resident_unchanged(module_before,after)
     print(f'PASS all {len(after)} checked resident module CRCs after ESP32 system exercises')
     sys.exit(0)
    uart.sendall(b'partial\x03')
    assert 'partial' in prompt()
    assert '\nESP32_OK\n' in prompt('echo ESP32_OK').replace('\r','')
    assert 'Q9X:' not in boot and 'platform module bound' not in boot
    assert 'RUNTIME_OK 4294967298 7' in prompt('runtimecheck')
    prompt('del /dd/runtime-check')
    if list((ROOT/'build/modules').glob('*-netprobe.bin')):
     first=prompt('mfree')
     for _ in range(2):
      probe=prompt('netprobe').splitlines()
      assert 'DHCP OK' in probe and 'ARP and ICMP OK' in probe and 'TCP echo OK' in probe
     assert prompt('mfree')==first, 'network probe leaked memory'
    prompt('porttest dirs')
    check_paths(prompt, '/term', '/f0')
    prompt('copy -?')
    crowded=prompt('mdir -u')
    assert '\nmdir\r' in crowded
    assert 'porttest' not in crowded and 'runtimecheck' not in crowded
    assert 'Good CRC' in prompt('ident -m ident')
    prompt('porttest clean')
    directory=prompt('mdir -u').replace('\r','')
    assert '\nkernel\nplatform\ninit\nioman\nscf\nscesp32\n' in directory
    extended=prompt('mdir -e')
    rows=[line for line in extended.splitlines() if re.match(r'^[0-9a-f]+ ',line)]
    assert rows and rows[0].startswith('3f410000 ') and rows[0].endswith('kernel')
    assert all(len(line.split()[0])==8 for line in rows), rows
    memory=prompt('mfree -e')
    # The shared q9sh (since 2026-12-09) takes about 8 KB more than the former ESP32 shell.
    assert float(re.search(r'Total RAM at startup:\s+([0-9.]+) KB',memory)[1]) > 300
    assert float(re.search(r'Current total free RAM:\s+([0-9.]+) KB',memory)[1]) > 150
    processes=prompt('procs')
    assert 'kernel' in processes and 'procs' in processes
    accounting=prompt('procs -bx')
    assert 'Preemptions -' in accounting
    kernel=prompt('ident -m kernel')
    assert 'Good CRC' in kernel and 'Good parity' in kernel and 'Xtensa obj' in kernel
    assert '\nalpha beta\ngamma\n' in prompt(ECHO+' -n "alpha beta" gamma').replace('\r','')
    assert '-z=<file>' in prompt(ECHO+' -?')
    prompt('date');prompt('sleep 2');prompt('tmode')
    prompt('tmode noecho');prompt('tmode echo')
    settings=prompt('tmode')
    assert 'intr=0x03 quit=0x05' in settings,settings
    prompt('tmode intr=0 quit=0')
    assert 'intr=0x00 quit=0x00' in prompt('tmode')
    prompt('tmode intr=3 quit=5')
    for option in ['pause','intr=5']:
     rejected=prompt('tmode '+option,success=False)
     assert 'options unchanged - Error #000:225' in rejected, rejected
     assert prompt('tmode')==settings

    resident=prompt('ident -m ident')
    assert 'Good CRC' in resident and 'Xtensa obj' in resident
    assert 'Good CRC' in prompt('ident /dd/CMDS/echo')
    for i in range(5):assert f'\nREUSE_{i}\n' in prompt(f'{ECHO} REUSE_{i}').replace('\r','')
    boot_ident=prompt('ident /dd/Q9Boot')
    check_boot_inventory(boot_ident)
    assert '221' in prompt('echo unavailable >/w',success=False)
    assert 'Q9_STARTUP_OK' not in boot
    assert 'module(s) in directory' not in boot
    assert 'runtimecheck' not in boot
    assert '\nESP32_DISK_OK\n' in prompt('echo ESP32_DISK_OK').replace('\r','')
    assert 'CMDS' in prompt('dir /dd')
    prompt(ECHO+' FILE_OK >/dd/probe')
    assert '\nFILE_OK\n' in prompt('list /dd/probe').replace('\r','')
    prompt('copy -v /dd/probe /dd/copied')
    assert '\nFILE_OK\n' in prompt('list /dd/copied').replace('\r','')
    assert '\nFILE_OK\n' in prompt(ECHO+' -z=/dd/probe').replace('\r','')
    assert 'probe' in prompt('dir -e /dd')
    prompt('del /dd/probe')
    prompt('del /dd/copied')
    prompt('makdir /dd/testdir')
    assert 'testdir' in prompt('dir /dd')
    assert '\nPIPE_OK\n' in prompt('echo PIPE_OK | '+ECHO+' -z').replace('\r','')
    porttest=prompt('porttest').replace('\r','')
    assert '\nSYSID_OK\n' in porttest
    assert '\nRAM_BANKS_OK\n' in porttest and '\nPREEMPT_WAIT_OK\n' in porttest
    assert '\nDIRECTORY_ORDER_OK\n' in porttest
    assert '\nACCOUNTING_SERVICES_OK\n' in porttest
    assert '\nSTRAP_RESUME_OK\n' in porttest
    common=Path(os.environ.get('Q9_TOOLS_ROOT',ROOT.parents[3]/'Q9-Tools'))/'ports/common'
    sys.path.insert(0, str(common))
    from q9_commands import commands
    for name in commands(native=False):
     if name=='help':
      assert 'Good CRC' in prompt('ident /dd/CMDS/help')
      continue
     usage=prompt('/dd/CMDS/'+name+(' --help' if name=='iso2kr' else ' -?'))
     assert 'Usage:' in usage or 'Syntax:' in usage,(name,usage)
    assert '/f0' in prompt('pwd')
    assert 'CMDS' in prompt('dir /f0')
    prompt('chd /dd/testdir')
    assert '/f0/testdir' in prompt('pwd')
    prompt('chd /dd')
    prompt(ECHO+' RENAMED_OK >/dd/rename-old')
    prompt('rename /dd/rename-old rename-new')
    assert 'RENAMED_OK' in prompt('list /dd/rename-new')
    prompt('del /dd/rename-new')
    before=prompt('mfree')
    for i in range(5):
     assert '\nAGAIN\n' in prompt('echo AGAIN | '+ECHO+' -z').replace('\r','')
    assert prompt('mfree')==before, 'process or pipe memory leaked'
    assert 'help ver chd chx' in prompt('help')   # built-in list of the shared q9sh
    after=resident_snapshot(command,transient_mdir=True)
    assert_resident_unchanged(module_before,after)
    print(f'PASS all {len(after)} checked resident module CRCs after ESP32 system exercises')
    print('PASS: Q9 boot, commands, RBF writes, pipes, timer preemption, kill/wait and exit status')
  finally:
   process.terminate()
   try:process.wait(timeout=3)
   except subprocess.TimeoutExpired:process.kill();process.wait()
   (ROOT/'build/system-test.log').write_bytes(log)
