"""Assemble the ESP32 loader and RBF volume for development or release."""
from flash_layout import RADIO, VOLUME_OFFSET, boot_volume
from sync_config import COMMAND_ORIGIN


def disk_commands(folder):
    for p in sorted(folder.glob('*.bin')):
        addr, name = p.stem.split('-',1)
        if int(addr,16)+0x10000 >= COMMAND_ORIGIN:
            yield name, p.read_bytes()


def assemble(loader, boot, programs):
    if not loader or 0x1000+len(loader)>VOLUME_OFFSET:
        raise ValueError('invalid ESP32 loader size')
    flash=bytearray(b'\xff'*(4*1024*1024))
    flash[0x1000:0x1000+len(loader)]=loader
    disk=boot_volume(boot)
    commands=disk.mkdir(disk.root_fd,'CMDS')
    system=disk.mkdir(disk.root_fd,'SYS')
    disk.add_file(system,'motd',b'Q9-OS on ESP32. /dd is persistent flash storage.\r\n')
    disk.add_file(disk.root_fd,'startup',b'wifijoin auto\r' if RADIO else b'')
    for name, data in programs:
        disk.add_file(commands,name,data,att=0x2d)
    if VOLUME_OFFSET+len(disk.img)>len(flash):
        raise ValueError('ESP32 flash overflow')
    flash[VOLUME_OFFSET:VOLUME_OFFSET+len(disk.img)]=disk.img
    return flash, disk.img
