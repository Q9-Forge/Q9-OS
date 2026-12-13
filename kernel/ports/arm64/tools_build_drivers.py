#!/usr/bin/env python3
#--------------------------------------------------------------------------------------------------
# File:         tools_build_drivers.py
#
# Description:  Build and validate native Q9-System Pi hardware drivers.
# Owner:        cla / afoe
# Version:      0.11
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-05| 0.11| Clarify native Q9-System driver description                                 | luc
#---------+-----+--------------------------------------------------------------------------+------
from pathlib import Path
import os
import struct
import subprocess
import sys
from shared_module import build_shared
sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'tools'))
from q9build.module_format import seal

here=Path(__file__).resolve().parent
repo=here.parents[2]
out=Path(sys.argv[1]);cc,ld=sys.argv[2:4]
tiny=Path(os.environ.get('Q9_TINYUSB_ROOT',str(out/'deps/tinyusb')))
revision='befe85e0e07afc0c87ca78598821c461d4229bc5'
if not (tiny/'src/tusb.c').is_file():
    tiny.mkdir(parents=True,exist_ok=True)
    subprocess.run(['git','-C',str(tiny),'init','-q'],check=True)
    subprocess.run(['git','-C',str(tiny),'fetch','-q','--depth','1','https://github.com/hathach/tinyusb.git',revision],check=True)
    subprocess.run(['git','-C',str(tiny),'checkout','-q','--detach','FETCH_HEAD'],check=True)
if subprocess.check_output(['git','-C',str(tiny),'rev-parse','HEAD'],text=True).strip()!='befe85e0e07afc0c87ca78598821c461d4229bc5':
    raise SystemExit('Unexpected TinyUSB revision')
native=here/'pi400/native'
usb=repo/'driver/usb'
video=repo/'driver/video/pi400'
common=repo/'kernel/core/q9k_string.c'
# TinyUSB's OSAL queue copies events through intptr_t aliases; its upstream
# build requires -fno-strict-aliasing. Omitting it corrupts event handling at O2.
flags=['--target=aarch64-none-elf','-mcpu=cortex-a72','-std=c11','-O2','-g','-ffreestanding','-fno-builtin','-fno-strict-aliasing',
       '-fno-stack-protector','-fpie','-fvisibility=hidden','-fno-jump-tables','-ffixed-x28','-mgeneral-regs-only',
       '-mstrict-align','-Wall','-Wextra','-Werror','-DQ9A_DRIVER_MODULE=1',
       '-DQ9A_PI_DEBUG='+os.environ.get('Q9A_PI_DEBUG','0'),'-DQ9A_PI_RECOVERY='+os.environ.get('Q9A_PI_RECOVERY','0'),
       '-I'+str(repo/'manager/fatfm/vendor'),'-I'+str(here),'-I'+str(repo/'include'),'-I'+str(here.parents[1]/'native'),'-I'+str(here.parents[1]/'core'),'-I'+str(here.parents[2]/'lib/q9rt/native'),'-I'+str(native),'-I'+str(native/'include'),'-I'+str(tiny/'src'),
       '-I'+str(Path(os.environ['Q9_TOOLS_ROOT'])/'ports/common/include')]
fat=repo/'manager/fatfm'
maintenance=repo/'driver/system/pi400'
groups={
 'sndfm':[repo/'manager/sound/sndfm.c',common],
 'sndmix':[repo/'manager/sound/sndmix.c',common],
 'sndnull':[repo/'driver/sound/null/sndnull.c',common],
 'sndpi':[repo/'driver/sound/pi400/sndpi.c',common],
 'maintpi':[maintenance/'maintenance.c',maintenance/'update.c',native/'update_format.c',native/'update_jump.S',repo/'kernel/core/fdt/memory.c',native/'firmware.c',common],
 'fatfm':[fat/'fatfm.c',fat/'string.c',fat/'vendor/ff.c',fat/'vendor/ffunicode.c',common],
 'sdpi':[repo/'driver/block/sd/pi400/device.c',repo/'driver/block/sd/common/sdhost.c',common],
 'winman':[video.parent/'winman/winman.c',common],
 'vidpi':[video/'display.c',video/'framebuffer.c',common],
 'usbhost':[usb/'pi400/keyboard.c',usb/'pi400/pcie.c',usb/'host/bus.c',usb/'host/keyboard.c',usb/'xhci/xhci.c',common],
 'usbdev':[usb/'pi400/device.c',*[tiny/'src'/p for p in ['tusb.c','common/tusb_fifo.c','device/usbd.c',
            'class/cdc/cdc_device.c','portable/synopsys/dwc2/dcd_dwc2.c','portable/synopsys/dwc2/dwc2_common.c']],common]
}
for name,sources in groups.items():
    folder=out/'drivers'/name;folder.mkdir(parents=True,exist_ok=True)
    (folder/'name.S').write_text('.section .rodata.module_name,"a"\n.global q9a_module_name\nq9a_module_name: .asciz "'+name+'"\n')
    objects=[]
    for i,source in enumerate([here/'drivers/entry.S',*sources,folder/'name.S']):
        obj=folder/(str(i)+'.o');objects.append(str(obj))
        subprocess.run([cc,*flags,'-c',str(source),'-o',str(obj)],check=True)
    elf=folder/(name+'.elf')
    subprocess.run([ld,'-m','aarch64elf','-static','--emit-relocs','--no-relax',*(['--wrap=dcd_event_handler'] if name=='usbdev' else []),'-T',str(here/'programs/shared_program.ld'),'-o',str(elf),*objects],check=True)
    rows=subprocess.check_output(['llvm-nm','-n',str(elf)],text=True).splitlines()
    symbols={r.split()[2]:int(r.split()[0],16) for r in rows if len(r.split())==3}
    packed=bytearray(build_shared(elf.read_bytes(),symbols['q9a_module_name'],stack_size=0))
    struct.pack_into('<HH',packed,0x12,0xd01 if name in ('fatfm','sndfm') else 0xe01,0xa000)
    (out/'modules'/(name+'.mod')).write_bytes(seal(packed))
    print(f'Built {name}.mod: {len(packed)} bytes, {struct.unpack_from("<I",packed,0x2c)[0]} bytes private state')
