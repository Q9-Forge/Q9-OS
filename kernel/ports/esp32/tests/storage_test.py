"""Real flash persistence, on-demand commands and Q9Boot failure tests in QEMU."""
import os,shutil,socket,subprocess,tempfile,time
from pathlib import Path
from boot_inventory import check_boot_inventory
ROOT=Path(__file__).resolve().parents[1]
# The shared q9sh (since 2026-12-09) has a built-in echo that shadows the Q9-Tools command; the
# checks of the moved and reinstalled command name /dd/CMDS/echo explicitly. Its boot shows the
# "Q9-OS/ESP32" banner (no module count, no startup marker).
ECHO='/dd/CMDS/echo'
BANNER='Q9-OS/ESP32'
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
 def attempt(self,command):
  """A command that is expected to fail: the result is checked by the caller."""
  self.uart.sendall(command.encode()+b'\r');text=self.read()
  assert 'PANIC' not in text,text
  return text
 def close(self):
  self.uart.close();self.process.terminate()
  try:self.process.wait(timeout=3)
  except subprocess.TimeoutExpired:self.process.kill();self.process.wait()
  self.output.close()
def file_sectors(image,path):
 def number(at,n):return int.from_bytes(image[at:at+n],'big')
 def sectors(fd):
  base=0x10000+fd*512;result=[]
  for at in range(base+16,base+508,5):
   count=number(at+3,2)
   if not count:break
   first=number(at,3);result.extend(range(first,first+count))
  return result,number(base+9,4)
 fd=number(0x10008,3)
 for component in path.split('/'):
  blocks,size=sectors(fd)
  directory=b''.join(image[0x10000+b*512:0x10200+b*512] for b in blocks)[:size]
  for at in range(0,size,32):
   raw=directory[at:at+29];name=bytes(v&127 for v in raw).split(b'\0',1)[0]
   if name.decode()==component:
    fd=int.from_bytes(directory[at+29:at+32],'big');break
  else:raise AssertionError('missing '+path)
 return sectors(fd)

with tempfile.TemporaryDirectory(prefix='q9-storage-') as folder:
 folder=Path(folder);image=folder/'flash.bin';shutil.copyfile(ROOT/'build/q9esp32-flash.bin',image)
 original=image.read_bytes()
 guest=Guest(image,folder)
 try:
  boot=guest.read();assert BANNER in boot and 'runtimecheck' not in boot,boot
  guest.command('echo echo SCRIPT_OK >/dd/check-script')
  assert 'SCRIPT_OK' in guest.command('/dd/check-script')
  before=guest.command('mdir -u');assert '\nident\r' not in before
  assert 'Q9Boot' in guest.command('dir /dd')
  assert 'Good CRC' in guest.command('ident /dd/CMDS/ident')
  assert '\nident\r' not in guest.command('mdir -u')
  guest.command('copy -v /dd/CMDS/echo /dd/moved-echo')
  guest.command('del /dd/CMDS/echo')
  assert 'MOVED_COMMAND_OK' in guest.command('/dd/moved-echo MOVED_COMMAND_OK').splitlines()
  guest.command('copy -v /dd/moved-echo /dd/CMDS/echo')
  assert 'REINSTALLED_OK' in guest.command(ECHO+' REINSTALLED_OK').splitlines()
  guest.command('echo PERSIST_AFTER_RESET >/dd/persistent')
  for name in ['one','two','three']:
   guest.command('copy -v /dd/CMDS/ident /dd/'+name)
  assert 'RUNTIME_OK' in guest.command('runtimecheck')
 finally:guest.close()
 after=image.read_bytes()
 assert after[:0x10000]==original[:0x10000], 'ROM loader changed'
 bootfile=(ROOT/'build/Q9Boot').read_bytes()
 assert after[0x20000:0x20000+len(bootfile)]==bootfile,'Q9Boot changed'
 guest=Guest(image,folder)
 try:
  assert BANNER in guest.read()
  assert 'MOVED_AFTER_RESET' in guest.command('/dd/moved-echo MOVED_AFTER_RESET').splitlines()
  boot_ident=guest.command('ident /dd/Q9Boot')
  check_boot_inventory(boot_ident)
  assert 'PERSIST_AFTER_RESET' in guest.command('list /dd/persistent')
  for name in ['one','two','three']:assert 'Good CRC' in guest.command('ident /dd/'+name)
  assert 'RUNTIME_OK' in guest.command('runtimecheck')
  guest.command('del /dd/persistent')
 finally:guest.close()
 # Invalid command CRC/relocation metadata must fail without leaking memory.
 import sys
 sys.path.insert(0, str(Path(__file__).resolve().parents[4] / 'tools'))
 from q9build.module_format import seal
 blocks,length=file_sectors(original,'CMDS/runtimecheck')
 command=bytearray(b''.join(original[0x10000+b*512:0x10200+b*512] for b in blocks)[:length])
 table=int.from_bytes(command[80:84],'little')
 for kind in ('crc','fixup-bound','duplicate-fixup','table-bound','entry-bound'):
  broken=bytearray(command)
  if kind=='crc':broken[100]^=1
  elif kind=='fixup-bound':broken[table+4:table+8]=(len(broken)+4).to_bytes(4,'little')
  elif kind=='duplicate-fixup':broken[table+12:table+16]=broken[table+4:table+8]
  elif kind=='table-bound':broken[80:84]=(len(broken)+4).to_bytes(4,'little')
  else:broken[36:40]=broken[76:80]
  if kind!='crc':
   broken=seal(broken)
  bad=bytearray(original)
  for i,b in enumerate(blocks):
   chunk=broken[i*512:(i+1)*512];bad[0x10000+b*512:0x10000+b*512+len(chunk)]=chunk
  image.write_bytes(bad);guest=Guest(image,folder)
  try:
   guest.read();before=guest.command('mfree')
   for repeat in range(3):
    rejected=guest.attempt('runtimecheck')
    # the loader's error (bad CRC 232, bad relocation table: not executable 234), and no
    # procedure file: the module bytes must not run as shell commands
    expected="can't execute runtimecheck - Error #000:"+('232' if kind=='crc' else '234')
    assert expected in rejected and 'RUNTIME_OK' not in rejected,(kind,rejected)
    assert 'ended with status' not in rejected,(kind,rejected)
   assert guest.command('mfree')==before,(kind,'memory leaked')
   assert 'RECOVERY_OK' in guest.command(ECHO+' RECOVERY_OK')
  finally:guest.close()
 # Required platform module: missing name and corrupted payload both stop boot.
 platform_offset=0x20000+int.from_bytes(original[0x20004:0x20008],'little')
 assert original[platform_offset:platform_offset+2]==b'\x54\x58'
 for corrupt in (False,True):
  bad=bytearray(original)
  at=platform_offset+(120 if corrupt else 88)
  bad[at]^=1;image.write_bytes(bad)
  guest=Guest(image,folder)
  try:
   text=guest.read(marker=b'\nB',timeout=5)
   assert 'Q9-OS ESP32 kernel' not in text,text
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
print('PASS compact Q9Boot, moved/reinstalled commands, relocation rejection, persistence and cold reboot')
