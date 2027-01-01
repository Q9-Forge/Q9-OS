#!/usr/bin/env python3
"""Build independent PIC ARM64 Q9 command images and a boot-module table."""
from pathlib import Path
import re
import json
import os
import shutil
import struct
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'tools'))
from q9build.bom import expand
from q9build.module_format import seal, FORMAT_REVISION, MODULE_SYNC
from q9build.device_descriptor import (BOOT_WINDOW_UNITS, REMOTE_TABS, window_selector, build_descriptor,
                                       build_remote_descriptor, build_block_descriptor)
from q9build import session_programs
from system_image import BASE_PROGRAMS, PI_PROGRAMS, DISK_COMMANDS, PI_DISK_COMMANDS, stage
import subprocess

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here.parents[2]/'tools/image/common'))
import distribution

out = Path(sys.argv[1]).resolve()
cc, ld = sys.argv[2:4]
tools_root = Path(os.environ.get('Q9_TOOLS_ROOT', here.parents[3] / 'Q9-Tools')).resolve()
port = tools_root / 'ports/common'
sys.path.insert(0, str(port))
import q9_commands as catalog
from q9_commands import commands
tool_manifest = commands(native=True)
canonical=set(tool_manifest)
if not (port/'native_runtime.c').is_file():
    raise SystemExit('Q9-Tools native runtime missing; set Q9_TOOLS_ROOT to its checkout')
folder = out / 'modules'
folder.mkdir(exist_ok=True)
programs = [('pipeman', -23), ('platform', -17), ('tkvirt', -1), ('rtvirt', -10), ('scpl011', -4), ('scf', -5), ('ioman', -6), ('rfm', -3), ('dwio', -8), ('sysgo', 24)]
programs += [(name, item[0]) for name,item in BASE_PROGRAMS.items()]
known={name for name,_ in programs}
programs += [(name,-18) for name in tool_manifest if name not in known]
disk_programs = [('diskhello', 25), ('diskother', 26)] if os.environ.get('Q9A_LOAD_TEST') == '1' else []
if os.environ.get('Q9A_PIPE_TEST')=='1': disk_programs += [('pipecheck',-25)]
if os.environ.get('Q9A_DEBUG_TEST')=='1': disk_programs += [('debugloop',-19),('debugguard',-20),('debugsleep',-21),('debugfp',-22)]
if os.environ.get('Q9A_BOARD')=='pi400':
    programs += [(name, item[0]) for name,item in PI_PROGRAMS.items()]
    programs=[('tkbcm' if name=='tkvirt' else 'scpicns' if name=='scpl011' else name,command) for name,command in programs]
programs += disk_programs
if os.environ.get('Q9A_DHF') == '1': programs += [('dhfmgr', -3), ('dhfdrv', -8)]
if os.environ.get('Q9A_RFM_TEST') == '1': programs += [('rfmcheck', 17), ('scfcheck', 18), ('optcheck', 20)]
pi400=os.environ.get('Q9A_BOARD')=='pi400'
target = 'pi400' if pi400 else 'arm64-virt'
disk_commands = expand(target, 'commands', tools=tool_manifest, arm_programs=DISK_COMMANDS,
                       pi_programs=PI_DISK_COMMANDS, shared=distribution.SHARED,
                       graphics=distribution.APPLICATIONS)
flags = (['-DQ9A_SD_BOOT=1'] if os.environ.get('Q9A_BOOT_SOURCE')=='sd' else []) + (['-DQ9A_BOARD_PI400=1'] if pi400 else []) + ['--target=aarch64-none-elf', '-mcpu=cortex-a72', '-std=c11', '-O2', '-g',
         '-ffreestanding', '-fno-builtin', '-fno-stack-protector', '-fpie',
         '-fvisibility=hidden', '-fno-jump-tables', '-mgeneral-regs-only', '-mstrict-align',
         '-Wall', '-Wextra', '-Werror', '-ffixed-x28', '-idirafter', str(here)]
for directory in (here.parents[2]/'include', here.parents[1]/'native', here.parents[1]/'core', here.parents[2]/'lib/q9rt/native'):
    flags.extend(['-idirafter', str(directory)])
objcopy = shutil.which('llvm-objcopy')
readelf = shutil.which('llvm-readelf')
if not objcopy or not readelf:
    raise SystemExit('ARM64 module build needs llvm-objcopy and llvm-readelf on PATH')
subprocess.run([cc, *flags, '-c', str(here/'programs/start.S'), '-o', str(folder/'start.o')], check=True)
subprocess.run([cc, *flags, '-c', str(here/'programs/system_start.S'), '-o', str(folder/'system_start.o')], check=True)
runtime_obj = folder/'tools_runtime.o'
port_flags = ['-D__Q9_NATIVE64__=1', '-I'+str(tools_root/'ports/common/include'), '-I'+str(here)]
subprocess.run([cc, *flags, *port_flags, '-c', str(port/'native_runtime.c'), '-o', str(runtime_obj)], check=True)
# Link the same service wrappers into sysgo, q9sh and merge.
q9rt = here.parents[2]/'lib/q9rt'
native_entry = folder/'native_entry.o'
plain_entry = folder/'plain_entry.o'
for obj, options in ((native_entry, []), (plain_entry, ['-DQ9_PLAIN_ARGUMENTS'])):
    subprocess.run([cc, *flags, *options, '-I'+str(here), '-I'+str(here.parents[2]/'include'),
                    '-c', str(q9rt/'native_entry.c'), '-o', str(obj)], check=True)
runtime = folder/'q9rt_native.o'
subprocess.run([cc, *flags, '-I'+str(here), '-I'+str(here.parents[2]/'include'),
                '-ffunction-sections', '-fdata-sections', '-c', str(q9rt/'q9rt_native.c'), '-o', str(runtime)], check=True)
power_operations = catalog.power_operations()
native_sources = {name:tools_root/source for name,source in
                  catalog.programs('shared','native','pi400','graphical').items()}
network_commands={}
if pi400 and os.environ.get('Q9A_WIFI_PROBE')=='1':
    programs.append(('sctty',-41))
    network_commands=distribution.NETWORK_COMMANDS
    # A RAM trial can be using an old SD tree with no network tools.
    sd_default = os.getenv('Q9A_BOOT_SOURCE') == 'sd' and os.getenv('Q9A_RESIDENT_COMMANDS', 'core') == 'core'
    if os.environ.get('Q9A_NETWORK_DISK', '1' if sd_default else '0') == '1':
        disk_commands=(*disk_commands,*network_commands)
    for name,number in network_commands.items():
        programs.append((name,number))
        native_sources[name]=here.parents[2]/'manager/network/native/command.c'


def build_session(name):
    """Compile and link one of the login programs, which keep private data."""
    from shared_module import build_shared
    label = folder/(name+'_name.S')
    label.write_text('.section .rodata.module_name,"a"\n.global q9a_module_name\n'
                     'q9a_module_name: .asciz "'+name+'"\n')
    objects = []
    for source in (*session_programs.sources(name), label):
        objects.append(folder/(name+'_'+source.stem+'.o'))
        subprocess.run([cc, *flags, *session_programs.options(name, 'ARM64'),
                        '-c', str(source), '-o', str(objects[-1])], check=True)
    elf = folder/(name+'.elf')
    subprocess.run([ld, '-m', 'aarch64elf', '-static', '--gc-sections', '--undefined=q9a_module_name',
                    '--emit-relocs', '--no-relax', '-T', str(here/'programs/shared_program.ld'),
                    '-o', str(elf), str(folder/'start.o'), *map(str, objects)], check=True)
    rows = subprocess.check_output(['llvm-nm', str(elf)], text=True).splitlines()
    offset = next(int(row.split()[0], 16) for row in rows if row.endswith(' q9a_module_name'))
    (folder/(name+'.mod')).write_bytes(build_shared(elf.read_bytes(), offset, SESSION_STACK))


SESSION_STACK = 32768           # the password file and the parameter block live on the stack
diagnostics = here.parents[2]/'kernel/tests/programs/diagnostics.c'
for name, command in programs:
    if not re.fullmatch('[a-z][a-z0-9]*', name): raise SystemExit('module names must be lowercase')
    if name in session_programs.PROGRAMS:
        build_session(name)
        continue
    source = native_sources.get(name)
    if name in ('probe','fault'): source = diagnostics
    if name in canonical: source = tools_root/tool_manifest[name]['source']
    if name in ('tkvirt','tkbcm'): source = here.parents[2]/'driver/timer/tkvirt/tkvirt.c'
    obj, elf, image, module = [folder / (name + ext) for ext in ['.o', '.elf', '.bin', '.mod']]
    if name == 'pipeman': source = here.parents[2]/'manager/pipe/pipe_common/pipe.c'
    if name == 'platform': source = here.parents[2]/'driver/system'/('pi400' if pi400 else 'virt')/'platform.c'
    if name == 'rtvirt': source = here.parents[2]/'driver/rtc/rtvirt/rtvirt.c'
    if name == 'ioman': source = here.parents[2]/'ioman/native/ioman.c'
    if name == 'scf': source = here.parents[2]/'manager/scf/scf_common/native.c'
    if name in ('scpl011','scpicns'): source = here.parents[2]/'driver/scf/scpicns/scpicns.c' if pi400 else here.parents[2]/'driver/scf/scpl011/scpl011.c'
    if name == 'sctty': source = here.parents[2]/'manager/pkman/native/tty.c'
    if name == 'dwio': source = here.parents[2]/'driver/remote/dwio/dwio.c'
    if name == 'rfm': source = here.parents[2]/'manager/rfm/rfm.c'
    if name == 'dhfmgr': source = here.parents[2]/'manager/dhf/dhfmgr.c'
    if name == 'dhfdrv': source = here.parents[2]/'driver/remote/dhf/dhfdrv.c'
    if name == 'sysgo': source = here.parents[2]/'cmds/sysgo/sysgo.c'
    if name == 'q9sh': source = here.parents[2]/'cmds/q9sh/q9sh.c'
    if name == 'optcheck': source = here/'tests/modules/optcheck.c'
    if name == 'scfcheck': source = here/'tests/modules/scfcheck.c'
    if name == 'rfmcheck': source = here/'tests/modules/rfmcheck.c'
    if name in ('diskhello','diskother'): source = here/'tests/modules/diskhello.c'
    if name=='pipecheck': source=here/'tests/modules/pipecheck.c'
    if name in ('debugloop','debugguard','debugsleep','debugfp'): source = here/'tests/modules'/(name+'.c')
    if name == 'spin': source = here/'tests/modules/spin.c'
    extra = port_flags if name in canonical else ['-I'+str(here)] if name in ('pipeman', 'platform', 'tkvirt', 'tkbcm', 'rtvirt', 'rfm', 'scf', 'scpl011', 'scpicns','sctty','dhfmgr','dhfdrv', 'ioman', 'dwio') else []
    if name == 'q9sh':
        # Native I$Create uses separate owner, group and public permission nibbles.
        extra = ['-I'+str(here.parents[2]/'include'), '-I'+str(q9rt), '-DQ9SH_Q9_RUNTIME', '-DQ9SH_NO_NATIVE_MAIN', '-DQ9SH_PLATFORM_NAME="ARM64"']
    if source is None: raise SystemExit('Missing command source for '+name)
    if source == diagnostics or name in native_sources:
        extra = ['-I'+str(here.parents[1]/'native')]
    if name in network_commands: extra += ['-I'+str(q9rt)]
    if name in power_operations: extra += ['-I'+str(q9rt), '-DQ9_POWER_OPERATION='+str(power_operations[name])]
    if name in ('version','uptime'): extra.append('-DQ9_NATIVE_PROGRAM')
    if name == 'ddsync': extra += ['-I'+str(q9rt), '-DQ9_INSTALL_IMAGE="q9pi400.img"']
    # The Pi 400 boots from FAT partition 1 (/sd0). Its system disk /dd is the RBF partition /c0
    # when that holds a complete system, otherwise the boot volume.
    if pi400 and name in ('ddsync', 'sysgo'): system_disk = ['-DQ9_BOOT_VOLUME="/sd0"', '-DQ9_SYSTEM_VOLUME="/c0"']
    else: system_disk = []
    extra += system_disk
    if name == 'merge': extra = ['-I'+str(here.parents[2]/'include'), '-I'+str(q9rt)]
    if name == 'sysgo':
        extra = ['-I'+str(here.parents[2]/'include'), '-I'+str(q9rt), *system_disk]
        if os.environ.get('Q9_BOOT_TIMING') == '1':
            extra.append('-DQ9_BOOT_TIMING=1')
            if os.environ.get('Q9_BOOT_TIMING_PORT') == 't0':
                extra.append('-DQ9_BOOT_TIMING_T0=1')
    subprocess.run([cc, *[f for f in flags if name!='debugfp' or f!='-mgeneral-regs-only'], *extra, *catalog.warnings(tool_manifest.get(name,{}),'clang'), '-DQ9A_COMMAND='+str(command), '-c', str(source), '-o', str(obj)], check=True)
    system_entry = folder/'system_start.o'
    if name in ('pipeman', 'platform', 'rtvirt', 'rfm', 'scf', 'scpl011', 'scpicns','sctty','dhfmgr','dhfdrv', 'ioman', 'dwio'):
        system_entry = folder/(name+'_start.o')
        entry = {'pipeman':'q9_pipe_init','platform': 'q9a_platform_start', 'rtvirt': 'q9a_rtc_start', 'rfm': 'q9a_rfm_start', 'scf': 'q9a_scf_start', 'scpl011': 'q9a_pl011_start', 'sctty':'q9_tty_init', 'scpicns': 'q9a_picns_start','dhfmgr': 'q9a_dhfmgr_start','dhfdrv': 'q9a_dhfdrv_start', 'ioman': 'q9a_ioman_start', 'dwio': 'q9a_dwio_start'}[name]
        subprocess.run([cc, *flags, '-DQ9A_SYSTEM_ENTRY='+entry, '-c', str(here/'programs/system_start.S'), '-o', str(system_entry)], check=True)
    linked = [system_entry if name in ('pipeman', 'platform', 'tkvirt', 'tkbcm', 'rtvirt', 'rfm', 'scf', 'scpl011', 'scpicns','sctty','dhfmgr','dhfdrv', 'ioman', 'dwio') else folder/'start.o', obj]
    if name == 'dhfdrv':
        transfer = folder/'dhf_transfer.o'
        subprocess.run([cc, *flags, '-c', str(here.parents[2]/'driver/remote/dhf/dhf_transfer.c'), '-o', str(transfer)], check=True)
        linked.append(transfer)
    if name == 'ioman':
        core = folder/'ioman_core.o'
        subprocess.run([cc, *flags, '-c', str(here.parents[2]/'ioman/core/q9ioman.c'), '-o', str(core)], check=True)
        linked.append(core)
    if name in canonical:
        startup = folder/(name+'_crt.o')
        subprocess.run([cc, *flags, *port_flags, '-DQ9A_TOOL_NAME="'+name+'"', '-c', str(port/'native_start.c'), '-o', str(startup)], check=True)
        linked += [startup, runtime_obj]
    if name == 'q9sh':
        params = folder/'q9param.o'
        subprocess.run([cc, *flags, '-I'+str(here.parents[2]/'include'), '-I'+str(q9rt), '-c',
                        str(q9rt/'q9param.c'), '-o', str(params)], check=True)
        linked += [native_entry, runtime, params]
    if name in ('sysgo','merge','ddsync'):
        linked.append(runtime)
    if name in network_commands:
        strings=folder/'net_strings.o'
        if name==next(iter(network_commands)):
            subprocess.run([cc,*flags,'-ffunction-sections','-c',str(here.parents[1]/'core/q9k_string.c'),'-o',str(strings)],check=True)
        linked.append(strings)
    if name in power_operations or name in network_commands:
        linked += [plain_entry, runtime]
    if name == 'sysgo':
        linked.append(native_entry)
    name_asm = folder/(name+'_name.S')
    name_obj = folder/(name+'_name.o')
    name_asm.write_text('.section .rodata.module_name, "a"\n.global q9a_module_name\nq9a_module_name:\n.asciz "'+name+'"\n')
    subprocess.run([cc, *flags, '-c', str(name_asm), '-o', str(name_obj)], check=True)
    linked.append(name_obj)
    if name == 'spin':
        loop = folder/'spin_loop.o'
        subprocess.run([cc, *flags, '-c', here/'tests/modules/spin.S', '-o', loop], check=True)
        linked.append(loop)
    trim = ['--gc-sections', '--undefined=q9a_module_name'] if runtime in linked else []
    subprocess.run([ld, '-m', 'aarch64elf', '-static', *trim, '--emit-relocs', '--no-relax', '-T',
                    str(here/'programs'/('program.ld' if name in ('pipeman', 'platform','tkvirt','tkbcm','rtvirt','rfm','scf','scpl011','scpicns','sctty','dhfmgr','dhfdrv','ioman','dwio') else 'shared_program.ld')), '-o', str(elf), *[str(x) for x in linked]], check=True)
    relocs = subprocess.check_output([readelf, '-r', str(elf)], text=True)
    if name not in ('pipeman', 'platform','tkvirt','tkbcm','rtvirt','rfm','scf','scpl011','scpicns','sctty','dhfmgr','dhfdrv','ioman','dwio'):
        from shared_module import build_shared
        rows=subprocess.check_output(['llvm-nm','-n',str(elf)],text=True).splitlines()
        symbols={r.split()[2]:int(r.split()[0],16) for r in rows if len(r.split())==3}
        packed=build_shared(elf.read_bytes(),symbols['q9a_module_name'],stack_size=tool_manifest[name].get('stack',16384) if name in canonical else 16384)
        module.write_bytes(packed);image.write_bytes(packed[88:])
        continue
    # A module can be loaded at any page-aligned address without absolute fixups.
    relocation_sections = relocs.split("Relocation section '.rela.image'", 1)
    image_relocs = relocation_sections[1].split('Relocation section', 1)[0] if len(relocation_sections) > 1 else ""
    allowed = {'CALL26', 'JUMP26', 'ADR_PREL_PG_HI21', 'ADR_PREL_LO21',
               'ADD_ABS_LO12_NC', 'LDST8_ABS_LO12_NC', 'LDST16_ABS_LO12_NC',
               'LDST32_ABS_LO12_NC', 'LDST64_ABS_LO12_NC', 'PREL32', 'PREL64',
               'CONDBR19', 'TSTBR14', 'LD_PREL_LO19'}
    unsupported = set(re.findall(r'R_AARCH64_(\w+)', image_relocs)) - allowed
    if unsupported:
        raise SystemExit(f'{name}: unsupported PIC relocations: {sorted(unsupported)}')
    subprocess.run([objcopy, '-O', 'binary', '--only-section=.image', str(elf), str(image)], check=True)
    payload = image.read_bytes()
    header = bytearray(0x58)
    rows = subprocess.check_output(['llvm-nm', '-n', str(elf)], text=True).splitlines()
    symbols = {r.split()[2]: int(r.split()[0], 16) for r in rows if len(r.split()) == 3}
    name_offset = symbols['q9a_module_name']
    size = len(header) + len(payload)
    assert symbols['__bss_start'] == size
    bss_size = symbols['__bss_end'] - symbols['__bss_start']
    struct.pack_into('<HHI', header, 0, MODULE_SYNC, FORMAT_REVISION, size)
    struct.pack_into('<I', header, 0xc, name_offset)
    system = name in ('pipeman', 'platform', 'tkvirt', 'tkbcm', 'rtvirt', 'rfm', 'scf', 'scpl011', 'scpicns','sctty','dhfmgr','dhfdrv', 'ioman', 'dwio')
    if system and bss_size:
        raise SystemExit(f'{name} must keep mutable state in the kernel-provided operations block')
    struct.pack_into('<HHHH', header, 0x10, 0x555, 0xe01 if name in ('scpl011', 'scpicns','sctty','dhfdrv', 'dwio') else 0xd01 if name in ('pipeman','rfm', 'scf','dhfmgr') else 0xc01 if system else 0x101, 0xa000 if system else 0x8000, 1)
    struct.pack_into('<I', header, 0x24, 0x58)
    struct.pack_into('<I', header, 0x2c, bss_size)
    struct.pack_into('<I', header, 0x30, 0 if system else 16384)
    module.write_bytes(seal(header + payload))
if pi400:
    driver_env=dict(os.environ,Q9_TOOLS_ROOT=str(tools_root))
    subprocess.run([sys.executable,str(here/'tools_build_drivers.py'),str(out),cc,ld],check=True,env=driver_env)
    if network_commands:
        from q9build.device_descriptor import build_local_descriptor
        (folder/'net.mod').write_bytes(build_local_descriptor('net','netip','wifipi'))
        (folder/'sock.mod').write_bytes(build_local_descriptor('sock','netip','wifipi'))
        for dev,driver in [('pty','pkdvr'),('rng','bcmrng')]:
            (folder/(dev+'.mod')).write_bytes(build_local_descriptor(dev,'rawfm',driver))
        for unit in range(2):
            dev='tty'+str(unit)
            config=dict(name=dev,manager='scf',driver='sctty',port=1+unit,
                        irq=1,mode=3,baud=9600,clock=1,path_options='console',
                        path_changes=REMOTE_TABS)
            (folder/(dev+'.mod')).write_bytes(build_descriptor(config))
        programs += [(name,-42-i) for i,name in enumerate(('pty','rng','tty0','tty1','rawfm','pkdvr','bcmrng'))]
        programs += [('sock',-40),('net',-36),('netip',-37),('wifipi',-38)]
    from q9build.device_descriptor import build_sound_descriptor
    sink=os.environ.get('Q9A_SOUND_DRIVER','sndpi')
    (folder/'snd.mod').write_bytes(build_sound_descriptor(sink))
    programs += [('sndfm',-27),('sndmix',-28),(sink,-29),('snd',-30)]
    programs += [('vidpi',-11),('usbhost',-12),('usbdev',-13),('sdpi',-14),('fatfm',-15),('maintpi',-16),('winman',-26),('rbf',-49),('rbram',-50)]
# A descriptor is constant data, not a callable program or system initializer.
descriptor_path = Path(os.environ.get('Q9A_TERM_CONFIG', here.parents[2]/'driver/scf/scpl011/desc/term.json'))
descriptor = json.loads(descriptor_path.read_text())
name = descriptor['name']
if name in {n for n, _ in programs} | {'init', 'kernel'}: raise SystemExit('duplicate descriptor module name')
module = folder/(name+'.mod')
module.write_bytes(build_descriptor(descriptor))
programs.append((name, -7))
serial_descriptor = None
graphical = pi400 and descriptor['port'] == 1
selector = window_selector(descriptor, descriptor['driver'] if graphical else 'scwin')
if graphical:
    defaults = json.loads((here/'pi400/native/windows.json').read_text())
    for unit in BOOT_WINDOW_UNITS:
        device = f'w{unit}'
        if device not in defaults:
            # Extra numbered descriptors default to cells of the 5 by 4 overview.
            x, y = (unit-1) % 5, (unit-1) // 5
            defaults[device] = dict(defaults['w2'], x=x*128//5, y=y*12,
                                    width=(x+1)*128//5-x*128//5, height=12)
        window = dict(descriptor, name=device, port=unit, window=defaults[device],
                      bindings=selector['bindings'])
        (folder/(device+'.mod')).write_bytes(build_descriptor(window))
        programs.append((device, -7))
(folder/'w.mod').write_bytes(build_descriptor(selector))
programs.append(('w', -7))
if pi400:
    serial_path = Path(os.environ.get('Q9A_T0_CONFIG', here/'pi400/native/t0.json'))
    serial_descriptor = json.loads(serial_path.read_text())
    serial_name = serial_descriptor['name']
    if serial_name in {n for n, _ in programs} | {'init', 'kernel'}:
        raise SystemExit('duplicate serial descriptor module name')
    (folder/(serial_name+'.mod')).write_bytes(build_descriptor(serial_descriptor))
    programs.append((serial_name, -7))
default_dd = here/'pi400/native/dd.json' if pi400 else here.parents[2]/('driver/remote/dhf/desc/dd.json' if os.environ.get('Q9A_DHF') == '1' else 'driver/remote/dwio/desc/dd.json')
remote_config = json.loads(Path(os.environ.get('Q9A_DD_CONFIG', default_dd)).read_text())
name = remote_config['name']
if name in {n for n, _ in programs} | {'init', 'kernel'}: raise SystemExit('duplicate remote descriptor name')
module = folder/(name+'.mod'); module.write_bytes(build_block_descriptor(remote_config) if pi400 else build_remote_descriptor(remote_config))
programs.append((name,-9))
# Further remote drives: Q9A_EXTRA_DEVICES lists descriptor files, separated like PATH. IOMan
# attaches up to Q9A_REMOTE_DEVICES drives; a descriptor with the manager, driver and port of
# an attached drive is another name for that drive (for example /h1 for the /dd hardware).
extra_names = []
# A Pi 400 always has these volumes (listed in the BOM, see pi400/native/*.json): /c0 is the RBF
# volume on SD partition 2, /data the free FAT32 volume on SD partition 3, /r0 the RAM disk.
# Q9A_EXTRA_DEVICES adds further descriptors.
extra_paths = [str(here/'pi400/native'/(n+'.json')) for n in ('c0', 'data', 'r0')] if pi400 else []
extra_paths += [p for p in os.environ.get('Q9A_EXTRA_DEVICES', '').split(os.pathsep) if p]
for extra_path in extra_paths:
    extra = json.loads(Path(extra_path).read_text())
    name = extra['name']
    built = {n for n, _ in programs}
    if name in built | {'init', 'kernel'}: raise SystemExit(f'duplicate remote descriptor name {name}')
    for needed in (extra['manager'], extra['driver']):
        if needed not in built: raise SystemExit(f'{name}: {needed} is not part of this build')
    # A descriptor with a partition is a local block volume (manager over the shared block driver).
    (folder/(name+'.mod')).write_bytes(build_block_descriptor(extra) if 'partition' in extra else build_remote_descriptor(extra))
    programs.append((name, -9)); extra_names.append(name)
from q9build.device_descriptor import build_pipe_descriptor
pipe_config=json.loads((here.parents[2]/'manager/pipe/pipe_arm64/desc/pipe.json').read_text())
(folder/(pipe_config['name']+'.mod')).write_bytes(build_pipe_descriptor(pipe_config))
programs.append((pipe_config['name'],-24))
# Portable init_data: m_exec locates the configuration table.
from q9build.init_module import build_init
config_path = Path(os.environ.get('Q9A_INIT_CONFIG', here/'init/default.json'))
(folder/'Init.mod').unlink(missing_ok=True)
config = {"install_name": "Q9-OS/ARM64", **json.loads(config_path.read_text())}
# The default disk selection follows the descriptor, including custom images.
if config.get('system_device', '/dd').lower() == '/dd':
    config['system_device'] = '/' + remote_config['name']
(folder/'init.mod').write_bytes(build_init(config))
programs.append(('init', -2))
# The kernel payload is emitted first by the loader build. Keep the remaining
# image layout and directory registration order in the same functional groups.
core_order = expand(target, 'core', disk=remote_config['name'], term=descriptor['name'],
                    serial=[serial_descriptor['name']] if serial_descriptor else [],
                    pipe=pipe_config['name'], extra=extra_names)
if pi400:
    core_order.append('q9sh')  # Only retained for explicit resident profiles.
by_name = dict(programs)
programs = [(name, by_name[name]) for name in core_order] + [item for item in programs if item[0] not in core_order]
built_names={name for name, _ in programs}
resident_profile=os.environ.get('Q9A_RESIDENT_COMMANDS','core')
# Focused QEMU tests can boot without the entire disk tool collection.
resident_names=set() if resident_profile in ('core','all') else set(resident_profile.split(','))
unknown=resident_names-built_names
if unknown: raise SystemExit('Unknown resident commands: '+', '.join(sorted(unknown)))
resident_shell=os.environ.get('Q9A_RESIDENT_SHELL')=='1'
programs=[item for item in programs if (not pi400 or item[0] not in ('rfm','dwio','rtvirt')) and item not in disk_programs and
          (resident_profile=='all' or item[0] in resident_names or item[0] not in disk_commands or (resident_shell and item[0]=='q9sh'))]
assets = distribution.desktop(built_names, after=distribution.PI_STARTUP) if pi400 else {}
procedures = {Path(path).name:data for path,data in assets.items() if path.startswith('SCRIPTS/')}
stage(out, disk_commands, procedures)
if pi400:
    image = out/'rootfs'
    (image/'DD/SYS/startup').unlink(missing_ok=True)
    distribution.stage(image/'DD', {path:data for path,data in assets.items()
                                    if not path.startswith('SCRIPTS/')}, index_name='assets.json')
    fonts = [Path(path).name for path in assets if path.startswith('SYS/FONTS/')]
    (image/'fonts.json').write_text(json.dumps(fonts) + '\n')
(out/'rootfs/arm64-tools.json').write_text(json.dumps({
    'installed':{name:tool_manifest[name]['source'] for name in tool_manifest},
    'unavailable':catalog.unavailable()},indent=2)+'\n')
assembly = ['.section .rodata.bootmodules, "a"']
for name, _ in programs:
    module = folder/(name+'.mod')
    assembly += ['.balign 4096', f'module_{name}:', f'.incbin "{module}"', f'module_{name}_end:']
assembly += ['.balign 8', '.global q9a_boot_modules', 'q9a_boot_modules:']
for name, _ in programs: assembly += [f'.quad module_{name}, module_{name}_end, 0xa647']
assembly += ['.global q9a_boot_info', 'q9a_boot_info:', '.quad 0x5141424f4f543031', f'.quad {len(programs)}', '.quad q9a_boot_modules', '.quad 0']
# Avoid leaving obsolete modules from earlier build profiles in the output.
for obsolete in folder.glob('*.mod'):
    if obsolete.stem not in built_names: obsolete.unlink()
(out/'bootmodules.S').write_text('\n'.join(assembly)+'\n')
print(f'Built {len(programs)} ARM64 Q9 boot modules; staged {len(disk_commands)} disk commands and {len(procedures)} procedures under {out / "rootfs/DD"}')

(out/'bootmodules.json').write_text(json.dumps([name for name, _ in programs], indent=2)+'\n')
