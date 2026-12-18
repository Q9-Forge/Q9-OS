#!/usr/bin/env python3
"""Exercise loader/kernel rejection of damaged and foreign-ABI modules."""
from pathlib import Path
import os
import shutil
import struct
import subprocess
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[4] / 'tools'))
from q9build.module_format import seal
from q9build.init_module import build_init

root = Path(__file__).resolve().parents[1]
out = root / 'build/validation-test'
subprocess.run(['sh', str(root/'build.sh'), str(out)], check=True,
               env={**os.environ, 'Q9A_BOOT_SOURCE': 'embedded', 'Q9A_VARIANT': 'console', 'Q9A_RESIDENT_COMMANDS': 'all'})
elf = (out/'q9boot.elf').read_bytes()
module = (out/'kernel.mod').read_bytes()


def symbols(path):
    rows = subprocess.check_output(['llvm-nm', '-n', str(path)], text=True).splitlines()
    return {r.split()[2]: int(r.split()[0], 16) for r in rows if len(r.split()) == 3}


def file_offset(image, address):
    phoff = struct.unpack_from('<Q', image, 32)[0]
    phsize, phcount = struct.unpack_from('<HH', image, 54)
    for index in range(phcount):
        p = phoff + index * phsize
        kind = struct.unpack_from('<I', image, p)[0]
        offset, base = struct.unpack_from('<QQ', image, p + 8)
        size = struct.unpack_from('<Q', image, p + 32)[0]
        if kind == 1 and base <= address < base + size:
            return offset + address - base
    raise AssertionError('module not in a file-backed ELF load segment')


def fix_header(data):
    data[:] = seal(data)


location = file_offset(elf, symbols(out/'q9boot.elf')['q9boot_kernel'])
echo_location = file_offset(elf, symbols(out/'q9boot.elf')['module_echo'])
cases = []
for name, field, value in [('program-old-create-abi',0x68,0xa646),('program-foreign-profile',0x60,0)]:
    size=struct.unpack_from('<I',elf,echo_location+4)[0]
    changed=bytearray(elf[echo_location:echo_location+size])
    struct.pack_into('<Q',changed,field,value);fix_header(changed)
    data=bytearray(elf);data[echo_location:echo_location+size]=changed
    cases.append((name,data,b'Q9 ARM64: invalid boot module',True,False))
for name, offset in [('kernel-bad-payload', 0x900), ('kernel-wrong-revision', 2), ('kernel-bad-parity', 0x16)]:
    data = bytearray(module); data[offset] ^= 1
    cases.append((name, data, b'Q9 boot: invalid kernel system module', False, True))
for name, offset, value in [('kernel-bad-entry', 0x24, len(module))]:
    data = bytearray(module); struct.pack_into('<I', data, offset, value)
    fix_header(data)
    cases.append((name, data, b'Q9 boot: invalid kernel system module', False, True))
for name, relative in [('command-bad-payload', 0x60), ('command-wrong-revision', 2)]:
    data = bytearray(elf); data[echo_location + relative] ^= 1
    # Command images are separate; the verified kernel must reject their corruption.
    cases.append((name, data, b'Q9 ARM64: invalid boot module', True, False))
profile_location = file_offset(elf, symbols(out/'q9boot.elf')['q9boot_kernel_profile'])
for name, offset, value in [('kernel-wrong-load', 8, 0x40300000), ('kernel-wrong-abi', 0, 0xa642)]:
    data = bytearray(elf); struct.pack_into('<Q', data, profile_location + offset, value)
    cases.append((name, data, b'Q9 boot: invalid kernel system module', False, False))
table_location = file_offset(elf, symbols(out/'q9boot.elf')['q9a_boot_modules'])
data = bytearray(elf); struct.pack_into('<Q', data, table_location + 16, 0xa642)
cases.append(('command-wrong-abi', data, b'Q9 ARM64: invalid boot module', True, False))
data = bytearray(elf); struct.pack_into('<Q', data, profile_location, 0xa646)
cases.append(('kernel-old-create-abi', data, b'Q9 boot: invalid kernel system module', False, False))
data = bytearray(elf); struct.pack_into('<Q', data, table_location + 16, 0xa646)
cases.append(('command-old-create-abi', data, b'Q9 ARM64: invalid boot module', True, False))
data = bytearray(elf); struct.pack_into('<Q', data, profile_location, 0xa644)
cases.append(('kernel-old-signal-abi', data, b'Q9 boot: invalid kernel system module', False, False))
data = bytearray(elf); struct.pack_into('<Q', data, table_location + 16, 0xa644)
cases.append(('command-old-signal-abi', data, b'Q9 ARM64: invalid boot module', True, False))
data = bytearray(elf); struct.pack_into('<Q', data, profile_location, 0xa641)
cases.append(('kernel-old-startup-abi', data, b'Q9 boot: invalid kernel system module', False, False))
data = bytearray(elf); struct.pack_into('<Q', data, table_location + 16, 0xa641)
cases.append(('command-old-startup-abi', data, b'Q9 ARM64: invalid boot module', True, False))
data=bytearray(elf);struct.pack_into('<Q',data,profile_location,0xa643)
cases.append(('kernel-old-private-image-abi',data,b'Q9 boot: invalid kernel system module',False,False))
data=bytearray(elf);struct.pack_into('<Q',data,table_location+16,0xa643)
cases.append(('command-old-private-image-abi',data,b'Q9 ARM64: invalid boot module',True,False))
# Data tables must be checked before a module can be registered or executed.
echo_module=(out/'modules/echo.mod').read_bytes()
idata,idref=struct.unpack_from('<II',echo_module,0x34)
for name,offset,value in [('idata-bounds',0x34,len(echo_module)),
                           ('idref-bounds',0x38,len(echo_module)),
                           ('idata-copy-overflow',idata+4,0xffffffff),
                           ('data-bias',0x44,struct.unpack_from('<I',echo_module,0x2c)[0]+1)]:
    changed=bytearray(echo_module);struct.pack_into('<I',changed,offset,value);fix_header(changed)
    data=bytearray(elf);data[echo_location:echo_location+len(changed)]=changed
    cases.append((name,data,b'Q9 ARM64: invalid boot module',True,False))

# A header change with repaired parity must still fail the whole-module CRC.
data = bytearray(module); data[8] ^= 1
struct.pack_into('<H', data, 86, struct.unpack_from('<H', data, 86)[0] ^ 1)
cases.append(('kernel-header-crc', data, b'Q9 boot: invalid kernel system module', False, True))
data = bytearray(module); data[-1] ^= 1
cases.append(('kernel-trailer-crc', data, b'Q9 boot: invalid kernel system module', False, True))
ticker_location = file_offset(elf, symbols(out/'q9boot.elf')['module_tkvirt'])
data = bytearray(elf); data[ticker_location + 0x60] ^= 1
cases.append(('ticker-bad-payload', data, b'Q9 ARM64: invalid boot module', True, False))
for component in ('ioman', 'scf', 'scpl011'):
    component_image = bytearray((out/'modules'/(component+'.mod')).read_bytes())
    offset = file_offset(elf, symbols(out/'q9boot.elf')['module_'+component])
    name_offset = struct.unpack_from('<I', component_image, 12)[0]
    component_image[name_offset] = ord('x')
    fix_header(component_image)
    data = bytearray(elf); data[offset:offset+len(component_image)] = component_image
    cases.append((component+'-missing', data, b'Q9: initial program failed' if component == 'ioman' else b'required I/O module missing: '+component.encode(), True, False))
descriptor_image = (out/'modules/term.mod').read_bytes()
descriptor_location = file_offset(elf, symbols(out/'q9boot.elf')['module_term'])
for label, offset, value in [('version', 128, 2), ('path-bounds', 136, len(descriptor_image)),
                              ('driver-offset', 108, len(descriptor_image)), ('mode', 100, 0),
                              ('bad-port', 88, 0), ('bad-irq', 144, 999), ('bad-baud', 148, 0),
                              ('unsupported-map', 168, 99)]:
    changed = bytearray(descriptor_image); struct.pack_into('<I', changed, offset, value); fix_header(changed)
    data = bytearray(elf); data[descriptor_location:descriptor_location+len(changed)] = changed
    cases.append(('term-'+label, data, b'Q9: initial program failed', True, False))
for field, name in [(104, 'manager'), (108, 'driver'), (12, 'descriptor')]:
    changed = bytearray(descriptor_image); offset = struct.unpack_from('<I', changed, field)[0]
    changed[offset] = ord('x'); fix_header(changed)
    data = bytearray(elf); data[descriptor_location:descriptor_location+len(changed)] = changed
    cases.append(('term-missing-'+name, data, b'Q9: initial program failed' if name == 'descriptor' else b'required I/O module missing:', True, False))
info_location = file_offset(elf, symbols(out/'q9boot.elf')['q9a_boot_info'])
data = bytearray(elf)
count, table = struct.unpack_from('<QQ', data, info_location + 8)
# Platform is first; preserve it while omitting the second (ticker) record.
data[table_location+24:table_location+(count-1)*24] = elf[table_location+48:table_location+count*24]
struct.pack_into('<Q', data, info_location + 8, count - 1)
cases.append(('ticker-missing', data, b'required ticker tkvirt not found', True, False))
data = bytearray(elf)
struct.pack_into('<QQ', data, info_location + 8, count - 1, table + 24)
cases.append(('platform-missing', data, b'required platform module not found', True, False))
init_location = file_offset(elf, symbols(out/'q9boot.elf')['module_init'])
init_module = (out/'modules/init.mod').read_bytes()
record = struct.unpack_from('<I', init_module, 0x24)[0]
rtc_location=file_offset(elf,symbols(out/'q9boot.elf')['module_rtvirt'])
rtc_module=(out/'modules/rtvirt.mod').read_bytes()
for name,invalid_ops in [('rtc-missing',False),('rtc-invalid-ops',True)]:
    changed=bytearray(rtc_module)
    if invalid_ops:
        entry=struct.unpack_from('<I',changed,0x24)[0]
        struct.pack_into('<II',changed,entry,0x52800000,0xd65f03c0) # return success without ops
    else:
        changed[struct.unpack_from('<I',changed,12)[0]]=ord('x')
    fix_header(changed)
    data=bytearray(elf);data[rtc_location:rtc_location+len(changed)]=changed
    cases.append((name,data,b'cannot initialize real-time clock',True,False))
# B_NOCLOCK suppresses even an unavailable configured RTC at cold start.
changed=bytearray(init_module)
rtc_name=struct.unpack_from('<I',changed,record+0x2c)[0]
changed[rtc_name]=ord('x');changed[record+0x56]=12;fix_header(changed)
data=bytearray(elf);data[init_location:init_location+len(changed)]=changed
cases.append(('rtc-manual-unavailable',data,b'Q9-OS/ARM64 q9sh ready',True,False))

for name, offset, value, width in [
    ('init-string-bounds', record+0x14, len(init_module), 'I'),
    ('init-string-header', record+0x14, 8, 'I'),
    ('init-process-zero', record+0x3c, 0, 'H'),
    ('init-paths-small', record+0x3e, 2, 'H'),
    ('init-paths-overflow', record+0x3e, 65, 'H'),
    ('init-slice-zero', record+0x44, 0, 'H'),
    ('init-tick-rate', record+0x42, 60, 'H'),
    ('init-events', record+0x40, 1, 'H'),
    ('init-signals-small', record+0x58, 1, 'H'),
    ('init-signals-overflow', record+0x58, 33, 'H'),
    ('init-record-missing', 0x24, 0, 'I'),
    ('init-compat', record+0x56, 2, 'B'),
    ('init-cache-list', record+0x5e, 88, 'I')]:
    modified = bytearray(init_module); struct.pack_into('<'+width, modified, offset, value)
    fix_header(modified)
    data = bytearray(elf); data[init_location:init_location + len(modified)] = modified
    cases.append((name, data, b'invalid init configuration', True, False))
# A valid but truncated record cannot extend into the name or CRC.
modified=bytearray(init_module)
struct.pack_into('<I',modified,0x24,(struct.unpack_from('<I',modified,12)[0]-4)&~3)
fix_header(modified)
data=bytearray(elf);data[init_location:init_location+len(modified)]=modified
cases.append(('init-record-truncated',data,b'invalid init configuration',True,False))
data = bytearray(elf)
# Remove init by module address, independent of its position in the table.
init_address = symbols(out/'q9boot.elf')['module_init']
entries = [data[table_location+i*24:table_location+(i+1)*24] for i in range(count)]
remaining = [entry for entry in entries if struct.unpack_from('<Q', entry)[0] != init_address]
assert len(remaining) == count-1
replacement = b''.join(remaining) + bytes(24)
data[table_location:table_location+count*24] = replacement
struct.pack_into('<Q', data, info_location + 8, count - 1)
cases.append(('init-missing', data, b'required init module not found', True, False))
modified = bytearray(init_module)
program_offset = struct.unpack_from('<I', modified, record+0x14)[0]
modified[program_offset:program_offset + 5] = b'nope\0'
fix_header(modified)
data = bytearray(elf); data[init_location:init_location + len(modified)] = modified
cases.append(('init-program-missing', data, b'cannot start init program', True, False))
modified[program_offset:program_offset + 5] = b'halt\0'
fix_header(modified)
data = bytearray(elf); data[init_location:init_location + len(modified)] = modified
cases.append(('init-alternate-program', data, b'Shutting down.', True, False))
modified[program_offset:program_offset + 6] = b'probe\0'
param_offset = struct.unpack_from('<I', modified, record+0x1c)[0]
modified[param_offset:param_offset+4] = b'/dd\0'
struct.pack_into('<I', modified, record+0x18, param_offset)
fix_header(modified)
data = bytearray(elf); data[init_location:init_location + len(modified)] = modified
cases.append(('init-program-parameters', data, b'/dd\r\n', True, False))
# The configured console name and descriptor name can change together.
# This must attach through the descriptor rather than a hardcoded /term route.
changed = bytearray(descriptor_image)
name_offset = struct.unpack_from('<I', changed, 12)[0]
changed[name_offset:name_offset+5] = b'tty0\0'; fix_header(changed)
data = bytearray(elf); data[descriptor_location:descriptor_location+len(changed)] = changed
changed = bytearray(init_module)
console_offset = struct.unpack_from('<I', changed, record+0x20)[0]
changed[console_offset:console_offset+6] = b'/tty0\0'; fix_header(changed)
data[init_location:init_location+len(changed)] = changed
cases.append(('term-alternate-console', data, b'Q9-OS/ARM64 q9sh ready', True, False))
# Move the table away from 0x58 and exercise non-default resource/slice values.
init_index=next(i for i,entry in enumerate(entries) if struct.unpack_from('<Q',entry)[0]==init_address)
for name, config, record_offset, marker in [
    ('init-scheduler-settings', {'initial_program':'probe','parameters':'scheduler-config','system_priority':120,'min_priority':100,'max_age':140},88,b'Scheduler init settings PASS'),
    ('init-large-process-table', {'initial_program':'halt','processes':65535},88,b'Shutting down.'),
    ('init-relocated-record', {'initial_program':'halt'}, 112, b'Shutting down.'),
    ('init-fixed-limits', {'initial_program':'probe','parameters':'init-fixed-limits','compat':8,'processes':3,'paths':4,'time_slice':3},88,b'Init limits and time-slice checks passed.'),
    ('init-configured-limits', {'initial_program':'probe','parameters':'init-limits','processes':3,'paths':4,'time_slice':3}, 88, b'Init limits and time-slice checks passed.')]:
    changed=build_init(config,record_offset)
    assert len(changed)<4096
    data=bytearray(elf);data[init_location:init_location+len(changed)]=changed
    struct.pack_into('<Q',data,table_location+init_index*24+8,init_address+len(changed))
    cases.append((name,data,marker,True,False))
qemu = shutil.which('qemu-system-aarch64') or '/opt/homebrew/bin/qemu-system-aarch64'
for name, data, marker, entered, is_kernel in cases:
    image = bytearray(elf) if is_kernel else data
    if is_kernel:
        image[location:location + len(data)] = data
    path = out/(name + '.elf'); path.write_bytes(image)
    command = [qemu, '-machine', 'virt,gic-version=2', '-cpu', 'cortex-a72', '-m', '128M',
               '-kernel', str(path), '-display', 'none', '-monitor', 'none', '-serial', 'stdio']
    process = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    try:
        output = process.communicate(timeout=2 if name=='init-configured-limits' else 1)[0]
    except subprocess.TimeoutExpired:
        process.terminate(); output = process.communicate(timeout=3)[0]
    finally:
        if process.poll() is None:
            process.kill(); process.wait()
    (out/(name + '.log')).write_bytes(output)
    assert marker in output, output
    # Loader rejection has a distinct diagnostic; successful handoff is silent.
    assert (b'Q9 boot: invalid kernel system module' not in output) == entered, output
    print(f'PASS {name}')
