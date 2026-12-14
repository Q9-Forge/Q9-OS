import os,subprocess,sys
from pathlib import Path
from flash_layout import VOLUME_OFFSET, SECTORS, BANK_SIZE, PAGE
from sync_config import COMMAND_ORIGIN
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
flash=bytearray(b'\xff'*(4*1024*1024))
loader=(OUT/'loader.bin').read_bytes()
if 0x1000+len(loader)>0x10000:raise ValueError('loader exceeds reserved flash')
flash[0x1000:0x1000+len(loader)]=loader
mods=OUT/'modules'
boot=bytearray(kernel.read_bytes())
for p in sorted(mods.glob('*.bin')):
 offset=int(p.stem.split('-')[0],16)+0x10000
 if offset>=COMMAND_ORIGIN:continue
 relative=offset-0x20000
 if relative!=len(boot):raise ValueError('boot modules must be contiguous')
 boot.extend(p.read_bytes())
(OUT/'Q9Boot').write_bytes(boot)
# Use the repository's RBF image builder and preserve a volume above the 64-KiB ROM-loader reservation.
sys.path.insert(0, str(ROOT.parents[2]/'tools/image/common'))
from rbf_image import RbfImage
disk=RbfImage(SECTORS,'Q9ESP32')
if len(boot)>BANK_SIZE:raise ValueError('Q9Boot exceeds its reserved flash bank')
# Reserve full aligned extents. SS_Size changes logical length without freeing
# sectors, so updates never depend on the free-space layout.
for name,first,data in [('Q9Boot',PAGE//512,boot),('Q9Boot.new',(PAGE+BANK_SIZE)//512,b'')]:
 disk.add_file(disk.root_fd,name,data,data_lsn=first,reserve_bytes=BANK_SIZE)
commands=disk.mkdir(disk.root_fd,'CMDS')
system=disk.mkdir(disk.root_fd,'SYS')
disk.add_file(system,'motd',b'Q9-OS on ESP32. /dd is persistent flash storage.\r\n')
# Keep the message available for an explicit `list /dd/SYS/motd`, but keep
# the normal boot path quiet so the kernel sign-on is the only banner.
disk.add_file(system,'startup',b'')
for p in sorted(mods.glob('*.bin')):
 name=p.stem.split('-',1)[1]
 offset=int(p.stem.split('-')[0],16)+0x10000
 if offset >= COMMAND_ORIGIN:
  disk.add_file(commands,name,p.read_bytes(),att=0x2d)
flash[VOLUME_OFFSET:VOLUME_OFFSET+len(disk.img)]=disk.img
(OUT/'disk.img').write_bytes(disk.img)
(OUT/'q9esp32-flash.bin').write_bytes(flash)
