import os,subprocess,sys
from seal import seal_crc
from pathlib import Path
ROOT=Path(__file__).resolve().parent
OUT=ROOT/'build'
prefix=os.environ.get('Q9E_CC','xtensa-esp32-elf-gcc').removesuffix('gcc')
def run(*args):subprocess.run(list(map(str,args)),check=True)
run(prefix+'objcopy','--only-section=.iram',OUT/'kernel.elf',OUT/'loader.elf')
run(sys.executable,'-m','esptool','--chip','esp32','elf2image','--flash_mode','dio','--flash_freq','40m','--flash_size','4MB','-o',OUT/'loader.bin',OUT/'loader.elf')
run(prefix+'objcopy','-O','binary','--only-section=.text','--only-section=.rodata','--only-section=.data',OUT/'kernel.elf',OUT/'kernel.bin')
kernel=OUT/'kernel.bin'
run(prefix+'objcopy','-O','binary','--only-section=.kernel_iram',OUT/'kernel.elf',OUT/'kernel-iram.bin')
kernel.write_bytes(kernel.read_bytes()+(OUT/'kernel-iram.bin').read_bytes())
run(OUT/'modfix',kernel)
seal_crc(kernel)
flash=bytearray(b'\xff'*(4*1024*1024))
loader=(OUT/'loader.bin').read_bytes()
if 0x1000+len(loader)>0x10000:raise ValueError('loader exceeds reserved flash')
flash[0x1000:0x1000+len(loader)]=loader
mods=OUT/'modules'
boot=bytearray(kernel.read_bytes())
for p in sorted(mods.glob('*.bin')):
 offset=int(p.stem.split('-')[0],16)+0x10000
 if offset>=0x230000:continue
 relative=offset-0x20000
 if relative!=len(boot):raise ValueError('boot modules must be contiguous')
 boot.extend(p.read_bytes())
(OUT/'Q9Boot').write_bytes(boot)
# Use the repository's RBF image builder and preserve a volume above the 64-KiB ROM-loader reservation.
import importlib.util
spec=importlib.util.spec_from_file_location('q9_rbf',ROOT.parents[1]/'tools/image/x86/mk_rbf_disk.py')
rbf=importlib.util.module_from_spec(spec);spec.loader.exec_module(rbf)
disk=rbf.RbfImage(8064,'Q9ESP32')
disk.add_file(disk.root_fd,'Q9Boot',boot,att=0x2d,data_lsn=128)
commands=disk.mkdir(disk.root_fd,'CMDS')
system=disk.mkdir(disk.root_fd,'SYS')
# Q9E_TREE: a /dd tree of tools/image/q9tree.py (full image, tools/image/esp32/mk_full_image.sh). Its
# files go to the volume except the commands, which come from the module build below.
tree=os.environ.get('Q9E_TREE')
entries=[l.split(' ',3) for l in Path(tree+'.manifest').read_text().splitlines() if l] if tree else []
places={e[1].upper() for e in entries}
dirs={'':disk.root_fd,'CMDS':commands,'SYS':system}
def directory(path):
 if path not in dirs:
  parent,_,name=path.rpartition('/')
  dirs[path]=disk.mkdir(directory(parent),name)
 return dirs[path]
for kind,place,_,_ in entries:
 if place.upper().startswith('CMDS/') or place.upper()=='Q9BOOT':continue
 if kind=='d':directory(place);continue
 data=Path(tree,place).read_bytes()
 if kind=='t':data=data.replace(b'\r\n',b'\r').replace(b'\n',b'\r')
 parent,_,name=place.rpartition('/')
 disk.add_file(directory(parent),name,data,att=0x2d if kind=='x' else 0x1b)
if 'SYS/MOTD' not in places:
 disk.add_file(system,'motd',b'Q9-OS on ESP32. /dd is persistent flash storage.\r\n')
# Keep the message available for an explicit `list /dd/SYS/motd`, but keep
# the normal boot path quiet so the kernel sign-on is the only banner.
if 'SYS/STARTUP' not in places:
 disk.add_file(system,'startup',b'')
for p in sorted(mods.glob('*.bin')):
 name=p.stem.split('-',1)[1]
 offset=int(p.stem.split('-')[0],16)+0x10000
 if offset >= 0x230000:
  disk.add_file(commands,name,p.read_bytes(),att=0x2d)
flash[0x10000:0x400000]=disk.img
(OUT/'disk.img').write_bytes(disk.img)
(OUT/'q9esp32-flash.bin').write_bytes(flash)
