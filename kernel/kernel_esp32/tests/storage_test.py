"""Real flash persistence, on-demand commands and Q9Boot failure tests in QEMU."""
import os,shutil,socket,subprocess,tempfile,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
QEMU=os.environ.get('Q9E_QEMU','qemu-system-xtensa')
class Guest:
 def __init__(self,image,folder):
  self.path=str(folder/'uart');Path(self.path).unlink(missing_ok=True)
  self.output=open(folder/'qemu.log','ab')
  self.process=subprocess.Popen([QEMU,'-M','esp32','-display','none','-monitor','none','-chardev',f'socket,id=uart,path={self.path},server=on,wait=on','-serial','chardev:uart','-drive',f'file={image},if=mtd,format=raw'],stdout=self.output,stderr=self.output)
  self.uart=socket.socket(socket.AF_UNIX);deadline=time.monotonic()+10
  while True:
   try:self.uart.connect(self.path);break
   except (FileNotFoundError,ConnectionRefusedError):
    if time.monotonic()>deadline:raise RuntimeError('QEMU failed to start')
    time.sleep(.02)
  self.uart.settimeout(.1)
 def read(self,marker=b'q9$ ',timeout=15):
  data=bytearray();deadline=time.monotonic()+timeout
  while marker not in data and time.monotonic()<deadline:
   try:data.extend(self.uart.recv(8192))
   except socket.timeout:pass
  assert marker in data,data.decode(errors='replace')
  return data.decode(errors='replace')
 def command(self,command):
  self.uart.sendall(command.encode()+b'\r');text=self.read()
  assert 'PANIC' not in text and 'ended with status' not in text,text
  return text
 def close(self):
  self.uart.close();self.process.terminate()
  try:self.process.wait(timeout=3)
  except subprocess.TimeoutExpired:self.process.kill();self.process.wait()
  self.output.close()
with tempfile.TemporaryDirectory(prefix='q9-storage-') as folder:
 folder=Path(folder);image=folder/'flash.bin';shutil.copyfile(ROOT/'build/q9esp32-flash.bin',image)
 original=image.read_bytes()
 guest=Guest(image,folder)
 try:
  boot=guest.read();assert '17 module(s)' in boot and 'runtimecheck' not in boot
  before=guest.command('mdir -u');assert '\nident\r' not in before
  assert 'Q9Boot' in guest.command('dir /dd')
  assert 'Good CRC' in guest.command('ident /dd/CMDS/ident')
  assert '\nident\r' in guest.command('mdir -u')
  guest.command('echo PERSIST_AFTER_RESET >/dd/persistent')
  for name in ['one','two','three']:
   guest.command('copy -v /dd/CMDS/ident /dd/'+name)
  assert 'RUNTIME_OK' in guest.command('runtimecheck')
 finally:guest.close()
 after=image.read_bytes()
 assert after[:0x10000]==original[:0x10000], 'ROM loader changed'
 bootfile=(ROOT/'build/Q9Boot').read_bytes()
 assert after[0x20000:0x20000+len(bootfile)]==bootfile,'Q9Boot changed'
 for module in (ROOT/'build/modules').glob('*.bin'):
  start=int(module.name.split('-')[0],16)+0x10000
  if start>=0x230000:assert after[start:start+module.stat().st_size]==module.read_bytes(),module
 guest=Guest(image,folder)
 try:
  assert 'Q9_STARTUP_OK' in guest.read()
  assert 'PERSIST_AFTER_RESET' in guest.command('list /dd/persistent')
  for name in ['one','two','three']:assert 'Good CRC' in guest.command('ident /dd/'+name)
  assert 'RUNTIME_OK' in guest.command('runtimecheck')
  guest.command('del /dd/persistent')
 finally:guest.close()
 # Missing Q9Boot must stop before kernel entry, without a fallback boot address.
 bad=bytearray(original);root=int.from_bytes(bad[0x10008:0x1000b],'big')
 fd=0x10000+root*512;data=int.from_bytes(bad[fd+16:fd+19],'big')
 entry=0x10000+data*512+64
 assert bad[entry:entry+6]==b'Q9Boo\xf4'
 bad[entry]=ord('X');image.write_bytes(bad)
 guest=Guest(image,folder)
 try:
  text=guest.read(marker=b'\nB',timeout=5)
  assert 'Q9-OS ESP32 kernel' not in text,text
 finally:guest.close()
 # Valid filename, corrupt kernel body: CRC must prevent entry.
 bad=bytearray(original);bad[0x20000+256]^=1;image.write_bytes(bad)
 guest=Guest(image,folder)
 try:
  text=guest.read(marker=b'\nB',timeout=5)
  assert 'Q9-OS ESP32 kernel' not in text,text
 finally:guest.close()
print('PASS Q9Boot lookup/CRC, demand loading, >32 KB persistent writes and cold reboot')
