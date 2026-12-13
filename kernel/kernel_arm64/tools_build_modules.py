#!/usr/bin/env python3
"""Build independent PIC ARM64 Q9 command images and a boot-module table."""
from pathlib import Path
import re
import json
import os
import shutil
import struct
from module_format import seal, FORMAT_REVISION, MODULE_SYNC
from device_descriptor import build_descriptor, build_remote_descriptor, build_block_descriptor
from system_image import DISK_COMMANDS, PI_DISK_COMMANDS, stage
import subprocess
import sys

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here.parents[1]/'tools/image/common'))
from procedures import WINDOW_SCRIPTS, procedure, select_font

out = Path(sys.argv[1]).resolve()
cc, ld = sys.argv[2:4]
tools_root = Path(os.environ.get('Q9_TOOLS_ROOT', here.parents[2] / 'Q9-Tools')).resolve()
port = tools_root / 'ports/common'
sys.path.insert(0, str(port))
from q9_commands import commands
tool_manifest = commands(native=True)
canonical=set(tool_manifest)
if not (port/'native_runtime.c').is_file():
    raise SystemExit('Q9-Tools native runtime missing; set Q9_TOOLS_ROOT to its checkout')
folder = out / 'modules'
folder.mkdir(exist_ok=True)
programs = [('pipeman',-23), ('platform', -17), ('tkvirt', -1), ('rtvirt', -10), ('scpl011', -4), ('scf', -5), ('ioman', -6), ('rfm', -3), ('dwio', -8), ('sysgo', 24), ('q9sh', 0), ('version', 2), ('mfree', 3), ('mdir', 4),
            ('procs', 5), ('uptime', 6), ('echo', 7), ('sleep', 8), ('fault', 9),
            ('reboot', 10), ('halt', 11), ('probe', 12), ('spin', 13), ('dump', 14), ('ident', 15), ('tmode', 19), ('dir', 21), ('pwd', 22), ('del', 23), ('load', 27), ('link', 28), ('unlink', 29), ('makdir', 30), ('deldir', 31), ('date', 32)]
known={name for name,_ in programs}
programs += [(name,-18) for name in tool_manifest if name not in known]
disk_programs = [('diskhello', 25), ('diskother', 26)] if os.environ.get('Q9A_LOAD_TEST') == '1' else []
if os.environ.get('Q9A_PIPE_TEST')=='1': disk_programs += [('pipecheck',-25)]
if os.environ.get('Q9A_DEBUG_TEST')=='1': disk_programs += [('debugloop',-19),('debugguard',-20),('debugsleep',-21),('debugfp',-22)]
if os.environ.get('Q9A_BOARD')=='pi400':
    programs += [('update', 33),('usbstat',34),('sdinfo',35),('usbinstall',36),('display',37),('window',38),('wgfx',39),('gfxbench',40),('play',41),('merge',42),('gplist',43)]
    programs=[('tkbcm' if name=='tkvirt' else 'scpicns' if name=='scpl011' else name,command) for name,command in programs]
programs += disk_programs
if os.environ.get('Q9A_DHF') == '1': programs += [('dhfmgr', -3), ('dhfdrv', -8)]
if os.environ.get('Q9A_RFM_TEST') == '1': programs += [('rfmcheck', 17), ('scfcheck', 18), ('optcheck', 20)]
pi400=os.environ.get('Q9A_BOARD')=='pi400'
disk_commands=tuple(dict.fromkeys((PI_DISK_COMMANDS if pi400 else DISK_COMMANDS)+tuple(tool_manifest)))
flags = (['-DQ9A_SD_BOOT=1'] if os.environ.get('Q9A_BOOT_SOURCE')=='sd' else []) + (['-DQ9A_BOARD_PI400=1'] if pi400 else []) + ['--target=aarch64-none-elf', '-mcpu=cortex-a72', '-std=c11', '-O2', '-g',
         '-ffreestanding', '-fno-builtin', '-fno-stack-protector', '-fpie',
         '-fvisibility=hidden', '-fno-jump-tables', '-mgeneral-regs-only', '-mstrict-align',
         '-Wall', '-Wextra', '-Werror', '-ffixed-x28', '-idirafter', str(here)]
objcopy = shutil.which('llvm-objcopy')
readelf = shutil.which('llvm-readelf')
if not objcopy or not readelf:
    raise SystemExit('ARM64 module build needs llvm-objcopy and llvm-readelf on PATH')
subprocess.run([cc, *flags, '-c', str(here/'programs/start.S'), '-o', str(folder/'start.o')], check=True)
subprocess.run([cc, *flags, '-c', str(here/'programs/system_start.S'), '-o', str(folder/'system_start.o')], check=True)
runtime_obj = folder/'tools_runtime.o'
port_flags = ['-D__Q9_NATIVE64__=1', '-I'+str(tools_root/'ports/common/include'), '-I'+str(here)]
subprocess.run([cc, *flags, *port_flags, '-c', str(port/'native_runtime.c'), '-o', str(runtime_obj)], check=True)
common_programs = here.parents[1]/'cmds/common/programs'
for name, command in programs:
    if not re.fullmatch('[a-z][a-z0-9]*', name): raise SystemExit('module names must be lowercase')
    source = here.parents[1]/'driver/timer/tkvirt/tkvirt.c' if name in ('tkvirt','tkbcm') else tools_root/tool_manifest[name]['source'] if name in canonical else common_programs/'commands.c'
    obj, elf, image, module = [folder / (name + ext) for ext in ['.o', '.elf', '.bin', '.mod']]
    if name == 'pipeman': source = here.parents[1]/'manager/pipe/pipe_common/pipe.c'
    if name == 'platform': source = here.parents[1]/'driver/system'/('pi400' if pi400 else 'virt')/'platform.c'
    if name == 'rtvirt': source = here.parents[1]/'driver/rtc/rtvirt/rtvirt.c'
    if name == 'ioman': source = here.parents[1]/'ioman/ioman_common/native/ioman.c'
    if name == 'scf': source = here.parents[1]/'manager/scf/scf_common/native.c'
    if name in ('scpl011','scpicns'): source = here.parents[1]/'driver/scf/scpicns/scpicns.c' if pi400 else here.parents[1]/'driver/scf/scpl011/scpl011.c'
    if name == 'dwio': source = here.parents[1]/'driver/remote/dwio/dwio.c'
    if name == 'rfm': source = here.parents[1]/'fileman/rfm/rfm.c'
    if name == 'dhfmgr': source = here.parents[1]/'fileman/dhf/dhfmgr.c'
    if name == 'dhfdrv': source = here.parents[1]/'driver/remote/dhf/dhfdrv.c'
    if name in ('sysgo','merge'): source = here.parents[1]/'cmds/common'/(name+'.c')
    if name == 'q9sh': source = here.parents[1]/'cmds/q9sh/q9sh.c'
    if name == 'optcheck': source = here/'tests/modules/optcheck.c'
    if name == 'scfcheck': source = here/'tests/modules/scfcheck.c'
    if name in ('display','window','gplist','usbinstall','wgfx','gfxbench','play'):
        source = common_programs/(name+'.c')
    if name == 'rfmcheck': source = here/'tests/modules/rfmcheck.c'
    if name in ('diskhello','diskother'): source = here/'tests/modules/diskhello.c'
    if name=='pipecheck': source=here/'tests/modules/pipecheck.c'
    if name in ('debugloop','debugguard','debugsleep','debugfp'): source = here/'tests/modules'/(name+'.c')
    if name == 'spin': source = here/'tests/modules/spin.S'
    extra = port_flags if name in canonical else ['-I'+str(here)] if name in ('pipeman', 'platform', 'tkvirt', 'tkbcm', 'rtvirt', 'rfm', 'scf', 'scpl011', 'scpicns','dhfmgr','dhfdrv', 'ioman', 'dwio') else []
    if name == 'q9sh':
        # Native I$Create uses separate owner, group and public permission nibbles.
        extra = ['-I'+str(here.parents[1]/'include'), '-I'+str(here.parents[1]/'cmds/lib'), '-DQ9SH_FILE_ATTR=0x333', '-DQ9SH_Q9_RUNTIME', '-DQ9SH_NO_NATIVE_MAIN', '-DQ9SH_PLATFORM_NAME="ARM64"']
    if source.parent == common_programs:
        extra = ['-I'+str(here.parent/'kernel_common/native')]
    if name == 'usbinstall': extra += ['-DQ9_INSTALL_IMAGE="q9pi400.img"']
    if name == 'merge': extra = ['-I'+str(here.parents[1]/'include'), '-I'+str(here.parents[1]/'cmds/common')]
    if name == 'sysgo':
        extra = ['-I'+str(here.parents[1]/'include'), '-I'+str(here.parents[1]/'cmds/common'), '-DQ9_SYSTEM_BANNER="Q9 Operating System\\r\\nARM64"']
        if pi400:
            extra.append('-DQ9_STARTUP_PATH="/dd/startup"')
    subprocess.run([cc, *[f for f in flags if name!='debugfp' or f!='-mgeneral-regs-only'], *extra, *(['-Wno-deprecated-non-prototype'] if name=='iso2kr' else []), '-DQ9A_COMMAND='+str(command), '-c', str(source), '-o', str(obj)], check=True)
    system_entry = folder/'system_start.o'
    if name in ('pipeman', 'platform', 'rtvirt', 'rfm', 'scf', 'scpl011', 'scpicns','dhfmgr','dhfdrv', 'ioman', 'dwio'):
        system_entry = folder/(name+'_start.o')
        entry = {'pipeman':'q9_pipe_init','platform': 'q9a_platform_start', 'rtvirt': 'q9a_rtc_start', 'rfm': 'q9a_rfm_start', 'scf': 'q9a_scf_start', 'scpl011': 'q9a_pl011_start', 'scpicns': 'q9a_picns_start','dhfmgr': 'q9a_dhfmgr_start','dhfdrv': 'q9a_dhfdrv_start', 'ioman': 'q9a_ioman_start', 'dwio': 'q9a_dwio_start'}[name]
        subprocess.run([cc, *flags, '-DQ9A_SYSTEM_ENTRY='+entry, '-c', str(here/'programs/system_start.S'), '-o', str(system_entry)], check=True)
    linked = [obj] if name == 'spin' else [system_entry if name in ('pipeman', 'platform', 'tkvirt', 'tkbcm', 'rtvirt', 'rfm', 'scf', 'scpl011', 'scpicns','dhfmgr','dhfdrv', 'ioman', 'dwio') else folder/'start.o', obj]
    if name == 'dhfdrv':
        transfer = folder/'dhf_transfer.o'
        subprocess.run([cc, *flags, '-c', str(here.parents[1]/'driver/remote/dhf/dhf_transfer.c'), '-o', str(transfer)], check=True)
        linked.append(transfer)
    if name == 'ioman':
        core = folder/'ioman_core.o'
        subprocess.run([cc, *flags, '-c', str(here.parents[1]/'ioman/ioman_68k/q9ioman.c'), '-o', str(core)], check=True)
        linked.append(core)
    if name in canonical:
        startup = folder/(name+'_crt.o')
        subprocess.run([cc, *flags, *port_flags, '-DQ9A_TOOL_NAME="'+name+'"', '-c', str(port/'native_start.c'), '-o', str(startup)], check=True)
        linked += [startup, runtime_obj]
    if name == 'q9sh':
        native = folder/'q9sh_entry.o'
        runtime = folder/'q9rt_native.o'
        params = folder/'q9param.o'
        subprocess.run([cc, *flags, '-I'+str(here), '-I'+str(here.parents[1]/'include'), '-I'+str(here.parents[1]/'cmds/lib'), '-c',
                        str(here.parent/'kernel_common/native/programs/q9sh_entry.c'), '-o', str(native)], check=True)
        subprocess.run([cc, *flags, '-I'+str(here), '-I'+str(here.parents[1]/'include'), '-I'+str(here.parents[1]/'cmds/common'), '-c',
                        str(here.parent/'kernel_common/native/programs/q9rt_native.c'), '-o', str(runtime)], check=True)
        subprocess.run([cc, *flags, '-I'+str(here.parents[1]/'include'), '-I'+str(here.parents[1]/'cmds/lib'), '-c',
                        str(here.parents[1]/'cmds/lib/q9param.c'), '-o', str(params)], check=True)
        linked += [native, runtime, params]
    if name in ('sysgo','merge'):
        runtime = folder/'q9rt_native.o'
        subprocess.run([cc, *flags, '-I'+str(here), '-I'+str(here.parents[1]/'include'), '-I'+str(here.parents[1]/'cmds/common'), '-c',
                        str(here.parent/'kernel_common/native/programs/q9rt_native.c'), '-o', str(runtime)], check=True)
        linked.append(runtime)
    if name == 'sysgo':
        entry = folder/'sysgo_entry.o'
        subprocess.run([cc, *flags, '-I'+str(here), '-I'+str(here.parents[1]/'include'), '-c',
                        str(here.parent/'kernel_common/native/programs/sysgo_entry.c'), '-o', str(entry)], check=True)
        linked.append(entry)
    name_asm = folder/(name+'_name.S')
    name_obj = folder/(name+'_name.o')
    name_asm.write_text('.section .rodata.module_name, "a"\n.global q9a_module_name\nq9a_module_name:\n.asciz "'+name+'"\n')
    subprocess.run([cc, *flags, '-c', str(name_asm), '-o', str(name_obj)], check=True)
    linked.append(name_obj)
    subprocess.run([ld, '-m', 'aarch64elf', '-static', '--emit-relocs', '--no-relax', '-T',
                    str(here/'programs'/('program.ld' if name in ('pipeman', 'platform','tkvirt','tkbcm','rtvirt','rfm','scf','scpl011','scpicns','dhfmgr','dhfdrv','ioman','dwio') else 'shared_program.ld')), '-o', str(elf), *[str(x) for x in linked]], check=True)
    relocs = subprocess.check_output([readelf, '-r', str(elf)], text=True)
    if name not in ('pipeman', 'platform','tkvirt','tkbcm','rtvirt','rfm','scf','scpl011','scpicns','dhfmgr','dhfdrv','ioman','dwio'):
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
    system = name in ('pipeman', 'platform', 'tkvirt', 'tkbcm', 'rtvirt', 'rfm', 'scf', 'scpl011', 'scpicns','dhfmgr','dhfdrv', 'ioman', 'dwio')
    if system and bss_size:
        raise SystemExit(f'{name} must keep mutable state in the kernel-provided operations block')
    struct.pack_into('<HHHH', header, 0x10, 0x555, 0xe01 if name in ('scpl011', 'scpicns','dhfdrv', 'dwio') else 0xd01 if name in ('pipeman','rfm', 'scf','dhfmgr') else 0xc01 if system else 0x101, 0xa000 if system else 0x8000, 1)
    struct.pack_into('<I', header, 0x24, 0x58)
    struct.pack_into('<I', header, 0x2c, bss_size)
    struct.pack_into('<I', header, 0x30, 0 if system else 16384)
    module.write_bytes(seal(header + payload))
if pi400:
    driver_env=dict(os.environ,Q9_TOOLS_ROOT=str(tools_root))
    subprocess.run([sys.executable,str(here/'tools_build_drivers.py'),str(out),cc,ld],check=True,env=driver_env)
    from device_descriptor import build_sound_descriptor
    sink=os.environ.get('Q9A_SOUND_DRIVER','sndpi')
    (folder/'snd.mod').write_bytes(build_sound_descriptor(sink))
    programs += [('sndfm',-27),('sndmix',-28),(sink,-29),('snd',-30)]
    programs += [('vidpi',-11),('usbhost',-12),('usbdev',-13),('sdpi',-14),('fatfm',-15),('maintpi',-16),('winman',-26)]
# A descriptor is constant data, not a callable program or system initializer.
descriptor_path = Path(os.environ.get('Q9A_TERM_CONFIG', here.parents[1]/'driver/scf/scpl011/desc/term.json'))
descriptor = json.loads(descriptor_path.read_text())
name = descriptor['name']
if name in {n for n, _ in programs} | {'init', 'kernel'}: raise SystemExit('duplicate descriptor module name')
module = folder/(name+'.mod')
module.write_bytes(build_descriptor(descriptor))
programs.append((name, -7))
serial_descriptor = None
if pi400:
    if descriptor['port']==1:
        defaults=json.loads((here/'pi400/native/windows.json').read_text())
        # Extra numbered descriptors default to cells of the 5 by 4 overview.
        for unit in range(5,8):
            x,y=(unit-1)%5,(unit-1)//5
            defaults[f'w{unit}']=dict(defaults['w2'],x=x*128//5,y=y*12,
                                      width=(x+1)*128//5-x*128//5,height=12)
        for device,geometry in dict(defaults,w=None).items():
            unit=255 if device=='w' else int(device[1:])
            window=dict(descriptor,name=device,port=unit,
                        bindings={'input':{'module':'winman'},'output':{'module':'winman'}})
            if geometry: window['window']=geometry
            else:
                window.pop('window',None)
                window['candidates']=sorted(defaults,key=lambda n:int(n[1:]))
            (folder/(window['name']+'.mod')).write_bytes(build_descriptor(window))
            programs.append((window['name'],-7))
    serial_path = Path(os.environ.get('Q9A_T0_CONFIG', here/'pi400/native/t0.json'))
    serial_descriptor = json.loads(serial_path.read_text())
    serial_name = serial_descriptor['name']
    if serial_name in {n for n, _ in programs} | {'init', 'kernel'}:
        raise SystemExit('duplicate serial descriptor module name')
    (folder/(serial_name+'.mod')).write_bytes(build_descriptor(serial_descriptor))
    programs.append((serial_name, -7))
default_dd = here/'pi400/native/dd.json' if pi400 else here.parents[1]/('driver/remote/dhf/desc/dd.json' if os.environ.get('Q9A_DHF') == '1' else 'driver/remote/dwio/desc/dd.json')
remote_config = json.loads(Path(os.environ.get('Q9A_DD_CONFIG', default_dd)).read_text())
name = remote_config['name']
if name in {n for n, _ in programs} | {'init', 'kernel'}: raise SystemExit('duplicate remote descriptor name')
module = folder/(name+'.mod'); module.write_bytes(build_block_descriptor(remote_config) if pi400 else build_remote_descriptor(remote_config))
programs.append((name,-9))
# Further remote drives: Q9A_EXTRA_DEVICES lists descriptor files, separated like PATH. IOMan
# attaches up to Q9A_REMOTE_DEVICES drives; a descriptor with the manager, driver and port of
# an attached drive is another name for that drive (for example /h1 for the /dd hardware).
extra_names = []
for extra_path in [p for p in os.environ.get('Q9A_EXTRA_DEVICES', '').split(os.pathsep) if p]:
    extra = json.loads(Path(extra_path).read_text())
    name = extra['name']
    built = {n for n, _ in programs}
    if name in built | {'init', 'kernel'}: raise SystemExit(f'duplicate remote descriptor name {name}')
    for needed in (extra['manager'], extra['driver']):
        if needed not in built: raise SystemExit(f'{name}: {needed} is not part of this build')
    (folder/(name+'.mod')).write_bytes(build_remote_descriptor(extra))
    programs.append((name, -9)); extra_names.append(name)
from device_descriptor import build_pipe_descriptor
pipe_config=json.loads((here.parents[1]/'manager/pipe/pipe_arm64/desc/pipe.json').read_text())
(folder/(pipe_config['name']+'.mod')).write_bytes(build_pipe_descriptor(pipe_config))
programs.append((pipe_config['name'],-24))
# Portable init_data: m_exec locates the configuration table.
from init_module import build_init
config_path = Path(os.environ.get('Q9A_INIT_CONFIG', here/'init/default.json'))
(folder/'Init.mod').unlink(missing_ok=True)
(folder/'init.mod').write_bytes(build_init(json.loads(config_path.read_text())))
programs.append(('init', -2))
# The kernel payload is emitted first by the loader build. Keep the remaining
# image layout and directory registration order in the same functional groups.
core_order = (['platform', 'tkbcm', 'init', 'ioman', 'fatfm', 'sdpi', remote_config['name'],
               'scf', 'vidpi', 'winman', 'usbhost', 'usbdev', 'maintpi', 'scpicns', descriptor['name'],
               *([serial_descriptor['name']] if serial_descriptor else []), 'pipeman',pipe_config['name'], 'sysgo', 'q9sh']
              if pi400 else ['platform', 'tkvirt', 'init', 'ioman', 'scf', 'scpl011', descriptor['name'],
                             'rfm', 'dwio', remote_config['name'], *extra_names, 'rtvirt', 'pipeman',pipe_config['name'], 'sysgo'])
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
procedures = {}
if pi400:
    font_files = sorted((here.parents[1]/'driver/video/winman/fonts').glob('*.fnt'))
    for font in font_files:
        if not re.fullmatch(r'[a-z][a-z0-9]{0,22}', font.stem) or 'f'+font.stem in built_names:
            raise SystemExit('invalid or duplicate font procedure: '+font.stem)
        # A family file contains only GPLoad records. Selection belongs to the procedure.
        data = font.read_bytes()
        pos = 0
        group = data[2] if len(data) >= 3 else 0
        for slot, (width, height) in enumerate(((8, 16), (12, 32), (24, 32)), 1):
            size = 256 * height * (width // 4)
            header = struct.pack('>5B3H', 27, 0x2b, group, slot, 0x85, width, height, size)
            if not group or not data.startswith(header, pos):
                raise SystemExit('invalid GPLoad header in '+font.name)
            pos += len(header) + size
        if pos != len(data):
            raise SystemExit('truncated font or trailing display commands in '+font.name)
        procedures['f'+font.stem] = select_font(font.stem,group)
    procedures['gamestack'] = procedure(WINDOW_SCRIPTS/'gamestack')
    for script in sorted(WINDOW_SCRIPTS.glob('w*')):
        if not re.fullmatch(r'w[a-z0-9]{1,23}',script.name) or script.name in built_names:
            raise SystemExit('invalid or duplicate procedure: '+script.name)
        procedures[script.name] = procedure(script)
stage(out, disk_commands, procedures)
if pi400:
    startup = out/'rootfs/DD/startup'
    system_dir = startup.parent/'SYS'
    system_dir.mkdir(parents=True, exist_ok=True)
    (system_dir/'startup').unlink(missing_ok=True)
    shutil.copyfile(here/'pi400/native/startup', startup)
    cursors = system_dir/'CURSORS'
    cursors.mkdir(exist_ok=True)
    # Q9 two-bit cursor stream. No GCSet in the file.
    for name, slot, height in [('arrow', 1, 24), ('resize', 2, 16)]:
        art = (here.parents[1]/'driver/video/winman/cursors'/f'{name}.txt').read_text().splitlines()
        if len(art) > height or any(len(row)>16 for row in art):
            raise SystemExit('invalid cursor dimensions')
        pixels = ''.join(row.ljust(16,'.') for row in art).ljust(16*height,'.')
        image = bytes(sum('.#o+'.index(pixels[i+j]) << (2*j) for j in range(4))
                      for i in range(0,len(pixels),4))
        header = struct.pack('>5B3H',27,0x2b,0xcc,slot,0x86,16,height,len(image))
        (cursors/f'{name}.cur').write_bytes(header+image)
    # The horizontal and vertical arrows use the same two-bit GP format.
    def cursor(slot, art):
        pixels=''.join(art)
        image=bytes(sum('.#o+'.index(pixels[i+j]) << (2*j) for j in range(4))
                    for i in range(0,256,4))
        return struct.pack('>5B3H',27,0x2b,0xcc,slot,0x86,16,16,len(image))+image
    half=['................','................','....#......#....','...##......##...',
          '..#o#......#o#..','.#oo########oo#.','#oooooooooooooo#','oooooooooooooooo']
    horizontal=half+half[::-1]
    vertical=[''.join(col) for col in zip(*horizontal)]
    diagonal=[row.ljust(16,'.')[::-1] for row in
              (here.parents[1]/'driver/video/winman/cursors/resize.txt').read_text().splitlines()]
    (cursors/'edges.cur').write_bytes(cursor(3,horizontal)+cursor(4,vertical)+cursor(5,diagonal))
    fonts = system_dir/'FONTS'
    fonts.mkdir(exist_ok=True)
    for font in font_files:
        shutil.copyfile(font, fonts/font.name)
    (out/'rootfs/fonts.json').write_text(json.dumps([font.name for font in font_files]) + '\n')
(out/'rootfs/arm64-tools.json').write_text(json.dumps({
    'installed':{name:tool_manifest[name]['source'] for name in tool_manifest},
    'unavailable':json.loads((port/'unported.json').read_text())},indent=2)+'\n')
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
