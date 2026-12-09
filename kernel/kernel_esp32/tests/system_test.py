"""Boot the Q9 kernel, then exercise real command modules through q9sh/UART0."""
import json,os,re,socket,subprocess,tempfile,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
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
     if success and command != 'porttest': assert 'ended with status' not in text,text
     return text
    boot=prompt();assert 'Q9-OS/ESP32' in boot
    assert '\nESP32_OK\n' in prompt('echo ESP32_OK').replace('\r','')
    assert 'Q9X:' not in boot and 'platform module bound' not in boot
    assert 'RUNTIME_OK 4294967298 7' in prompt('runtimecheck')
    prompt('del /dd/runtime-check')
    prompt('porttest dirs')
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
    assert float(re.search(r'Total RAM at startup:\s+([0-9.]+) KB',memory)[1]) > 300
    assert float(re.search(r'Current total free RAM:\s+([0-9.]+) KB',memory)[1]) > 160
    processes=prompt('procs')
    assert 'kernel' in processes and 'procs' in processes
    accounting=prompt('procs -bx')
    assert 'Preemptions -' in accounting
    kernel=prompt('ident -m kernel')
    assert 'Good CRC' in kernel and 'Good parity' in kernel and 'Xtensa obj' in kernel
    assert '\nalpha beta\ngamma\n' in prompt('echo -n "alpha beta" gamma').replace('\r','')
    assert '-z=<file>' in prompt('echo -?')
    prompt('date');prompt('sleep 2');prompt('tmode')
    prompt('tmode noecho');prompt('tmode echo')
    settings=prompt('tmode')
    for option in ['page=7','bsl']:
     rejected=prompt('tmode '+option,success=False)
     assert 'options unchanged (error 000:225)' in rejected, rejected
     assert prompt('tmode')==settings

    resident=prompt('ident -m ident')
    assert 'Good CRC' in resident and 'Xtensa obj' in resident
    assert 'Good CRC' in prompt('ident /dd/CMDS/echo')
    for i in range(5):assert f'\nREUSE_{i}\n' in prompt(f'echo REUSE_{i}').replace('\r','')
    boot_ident=prompt('ident /dd/Q9Boot')
    assert boot_ident.count('Good CRC')==15 and boot_ident.count('Good parity')==15,boot_ident
    for name in ['kernel','platform','init','ioman','rbf','sysgo']:
     assert 'Header for:      '+name in boot_ident
    assert 'Q9_STARTUP_OK' not in boot
    assert 'module(s) in directory' not in boot
    assert 'runtimecheck' not in boot
    assert '\nESP32_DISK_OK\n' in prompt('echo ESP32_DISK_OK').replace('\r','')
    assert 'CMDS' in prompt('dir /dd')
    prompt('echo FILE_OK >/dd/probe')
    assert '\nFILE_OK\n' in prompt('list /dd/probe').replace('\r','')
    prompt('copy -v /dd/probe /dd/copied')
    assert '\nFILE_OK\n' in prompt('list /dd/copied').replace('\r','')
    assert '\nFILE_OK\n' in prompt('echo -z=/dd/probe').replace('\r','')
    assert 'probe' in prompt('dir -e /dd')
    prompt('del /dd/probe')
    prompt('del /dd/copied')
    prompt('makdir /dd/testdir')
    assert 'testdir' in prompt('dir /dd')
    assert '\nPIPE_OK\n' in prompt('echo PIPE_OK | echo -z').replace('\r','')
    porttest=prompt('porttest').replace('\r','')
    assert '\nRAM_BANKS_OK\n' in porttest and '\nPREEMPT_WAIT_OK\n' in porttest
    assert '\nDIRECTORY_ORDER_OK\n' in porttest
    assert '\nACCOUNTING_SERVICES_OK\n' in porttest
    assert '\nSTRAP_RESUME_OK\n' in porttest
    manifest=Path(os.environ.get('Q9_TOOLS_ROOT',ROOT.parents[2]/'Q9-Tools'))/'ports/common/commands.json'
    for name in json.loads(manifest.read_text()):
     if name=='help':
      assert 'Good CRC' in prompt('ident /dd/CMDS/help')
      continue
     usage=prompt(name+(' --help' if name=='iso2kr' else ' -?'))
     assert 'Usage:' in usage or 'Syntax:' in usage,(name,usage)
    assert '/dd' in prompt('pwd')
    prompt('chd /dd/testdir')
    assert '/dd/testdir' in prompt('pwd')
    prompt('chd /dd')
    prompt('echo RENAMED_OK >/dd/rename-old')
    prompt('rename /dd/rename-old rename-new')
    assert 'RENAMED_OK' in prompt('list /dd/rename-new')
    prompt('del /dd/rename-new')
    before=prompt('mfree')
    for i in range(5):
     assert '\nAGAIN\n' in prompt('echo AGAIN | echo -z').replace('\r','')
    assert prompt('mfree')==before, 'process or pipe memory leaked'
    assert 'built-ins' in prompt('help')
    print('PASS: Q9 boot, commands, RBF writes, pipes, timer preemption, kill/wait and exit status')
  finally:
   process.terminate()
   try:process.wait(timeout=3)
   except subprocess.TimeoutExpired:process.kill();process.wait()
   (ROOT/'build/system-test.log').write_bytes(log)
