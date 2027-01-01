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
bcm=repo/'driver/usb/bcm'
revision=(bcm/'tinyusb.rev').read_text().strip()
if not (tiny/'src/tusb.c').is_file():
    tiny.mkdir(parents=True,exist_ok=True)
    subprocess.run(['git','-C',str(tiny),'init','-q'],check=True)
    subprocess.run(['git','-C',str(tiny),'fetch','-q','--depth','1','https://github.com/hathach/tinyusb.git',revision],check=True)
    subprocess.run(['git','-C',str(tiny),'checkout','-q','--detach','FETCH_HEAD'],check=True)
if subprocess.check_output(['git','-C',str(tiny),'rev-parse','HEAD'],text=True).strip()!=revision:
    raise SystemExit('Unexpected TinyUSB revision')
native=here/'pi400/native'
usb=repo/'driver/usb'
video=repo/'driver/video/bcm'
common=repo/'kernel/core/q9k_string.c'
# TinyUSB's OSAL queue copies events through intptr_t aliases; its upstream
# build requires -fno-strict-aliasing. Omitting it corrupts event handling at O2.
flags=['--target=aarch64-none-elf','-mcpu=cortex-a72','-std=c11','-O2','-g','-ffreestanding','-fno-builtin','-fno-strict-aliasing',
       '-fno-stack-protector','-fpie','-fvisibility=hidden','-fno-jump-tables','-ffixed-x28','-mgeneral-regs-only',
       '-mstrict-align','-Wall','-Wextra','-Werror','-DQ9A_DRIVER_MODULE=1',
       '-DQ9A_PI_DEBUG='+os.environ.get('Q9A_PI_DEBUG','0'),'-DQ9A_PI_RECOVERY='+os.environ.get('Q9A_PI_RECOVERY','0'),
       '-I'+str(repo/'manager/fatfm/vendor'),'-I'+str(here),'-I'+str(repo/'include'),'-I'+str(here.parents[1]/'native'),'-I'+str(here.parents[1]/'core'),'-I'+str(here.parents[2]/'lib/q9rt/native'),'-I'+str(native),'-I'+str(native/'include'),'-I'+str(tiny/'src'),'-I'+str(bcm),
       '-I'+str(Path(os.environ['Q9_TOOLS_ROOT'])/'ports/common/include')]
fat=repo/'manager/fatfm'
maintenance=repo/'driver/system/pi400'
wireless=repo/'driver/network/pi400'
probe=[wireless/'probe.c',repo/'driver/sdio/common/discover.c',repo/'driver/network/brcm/chip.c',
       repo/'driver/network/brcm/firmware.c',repo/'driver/network/brcm/scan.c']
groups={
 'wifipi':[wireless/'device.c',*probe,common],
 'genet':[repo/'driver/network/genet/pi400.c',repo/'driver/network/genet/probe.c',common],
 'sndfm':[repo/'manager/sound/sndfm.c',common],
 'sndmix':[repo/'manager/sound/sndmix.c',common],
 'sndnull':[repo/'driver/sound/null/sndnull.c',common],
 'sndpi':[repo/'driver/sound/pi400/sndpi.c',common],
 'maintpi':[maintenance/'maintenance.c',maintenance/'update.c',native/'update_jump.S',repo/'kernel/core/fdt/memory.c',native/'firmware.c',common],
 'fatfm':[fat/'fatfm.c',fat/'string.c',fat/'vendor/ff.c',fat/'vendor/ffunicode.c',common],
 # Native RBF manager: the shared disk code of manager/rbf behind the block-manager interface.
 'rbf':[repo/'manager/rbf/rbf_native/rbffm.c',repo/'manager/rbf/common/rbf_format.c',common],
 'rbram':[repo/'driver/block/ram/rbram.c',common],
 'sdpi':[repo/'driver/block/sd/pi400/device.c',repo/'driver/block/sd/common/sdhost.c',common],
 'winman':[video.parent/'winman/winman.c',common],
 'vidpi':[video/'display.c',video/'framebuffer.c',common],
 'usbhost':[usb/'pi400/keyboard.c',usb/'pi400/pcie.c',usb/'host/bus.c',usb.parent/'input/hid.c',usb/'xhci/xhci.c',common],
 'usbdev':[bcm/'device.c',repo/'kernel/core/q9k_memmove.c',*[tiny/'src'/p for p in (bcm/'sources.txt').read_text().split()],common]
}
if os.environ.get('Q9A_WIFI_PROBE')=='1':
    groups['rawfm']=[repo/'manager/raw/native.c']
    groups['pkdvr']=[repo/'manager/pkman/native/device.c',common]
    groups['bcmrng']=[repo/'driver/scf/bcmrng/native.c']
    net=repo/'manager/network'
    groups['wifipi'].append(wireless/'trial.c')
    groups['netip']=[net/'native/path.c',common]+[net/'common'/f for f in ('module.c','service.c','tcp.c','route.c','dns.c')]
    flags.append('-DQ9A_WIFI_PROBE')
wolf_sources=[]
if os.environ.get('Q9A_WIFI_PROBE')=='1' and os.environ.get('Q9_WOLFSSL'):
    wolf=Path(os.environ['Q9_WOLFSSL']).resolve()
    from q9build.wolf import wpa_sources
    wpa=repo/'manager/network/wpa2'
    wolf_sources=wpa_sources(wolf)
    groups['wifipi'] += [repo/'kernel/core/q9k_memmove.c',wpa/'supplicant.c',*wolf_sources]
for name,sources in groups.items():
    folder=out/'drivers'/name;folder.mkdir(parents=True,exist_ok=True)
    (folder/'name.S').write_text('.section .rodata.module_name,"a"\n.global q9a_module_name\nq9a_module_name: .asciz "'+name+'"\n')
    objects=[]
    for i,source in enumerate([here/'drivers/entry.S',*sources,folder/'name.S']):
        obj=folder/(str(i)+'.o');objects.append(str(obj))
        extra=[]
        if name=='rbf':
            extra=['-I'+str(repo/'kernel/paramblock'),'-Wno-unused-function']
        if name=='wifipi' and wolf_sources:
            extra=['-DQ9_HOST_WPA','-DWOLFSSL_USER_SETTINGS','-I'+str(wpa),'-I'+str(wolf),'-I'+str(here/'boot')]
            if source in wolf_sources:
                extra+=['-Oz','-ffunction-sections','-fdata-sections','-Wno-error']
        subprocess.run([cc,*flags,*extra,'-c',str(source),'-o',str(obj)],check=True)
    elf=folder/(name+'.elf')
    subprocess.run([ld,'-m','aarch64elf','-static',*(['--gc-sections','-u','q9a_module_name'] if name=='wifipi' and wolf_sources else []),'--emit-relocs','--no-relax',*(['--wrap=dcd_event_handler'] if name=='usbdev' else []),'-T',str(here/'programs/shared_program.ld'),'-o',str(elf),*objects],check=True)
    rows=subprocess.check_output(['llvm-nm','-n',str(elf)],text=True).splitlines()
    symbols={r.split()[2]:int(r.split()[0],16) for r in rows if len(r.split())==3}
    packed=bytearray(build_shared(elf.read_bytes(),symbols['q9a_module_name'],stack_size=0))
    struct.pack_into('<HH',packed,0x12,0xd01 if name in ('fatfm','rbf','sndfm','netip','rawfm') else 0xe01,0xa000)
    (out/'modules'/(name+'.mod')).write_bytes(seal(packed))
    print(f'Built {name}.mod: {len(packed)} bytes, {struct.unpack_from("<I",packed,0x2c)[0]} bytes private state')
