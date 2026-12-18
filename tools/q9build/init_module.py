"""Q9 packed init_data profile, shared layout with the kernel core's init reader."""
import struct
from .module_format import seal, MODULE_SYNC, FORMAT_REVISION

RECORD_SIZE = 0x76
STRING_FIELDS = {
    'install_name': 0x0c, 'revision': 0x10, 'initial_program': 0x14,
    'parameters': 0x18, 'system_device': 0x1c, 'console': 0x20,
    'extensions': 0x24, 'ticker': 0x28, 'rtc': 0x2c, 'ioman': 0x30,
    'accounting': 0x34, 'preio': 0x5a,
}
DEFAULTS = dict(install_name='Q9 ARM64 development system', revision='Q9 ARM64 0.2',
    initial_program='sysgo', parameters='', system_device='/dd', console='/term',
    extensions='', ticker='tkvirt', rtc='', ioman='ioman', accounting='', preio='',
    processes=16, paths=64, events=0, tick_rate=100, time_slice=1,
    system_priority=128, min_priority=0, max_age=0, services=256,
    cpu_flags=0, max_signals=32, compat=0, site=0, cpu_type=0)
NUMERIC_FIELDS = {'processes':0x3c,'paths':0x3e,'events':0x40,'tick_rate':0x42,
    'time_slice':0x44,'system_priority':0x46,'min_priority':0x48,'max_age':0x4a,
    'services':0x4c,'cpu_flags':0x4e,'max_signals':0x58}

def build_init(config, record_offset=88, module_sync=MODULE_SYNC):
    if not isinstance(config, dict) or set(config) - set(DEFAULTS):
        raise ValueError('unknown init fields')
    config = {**DEFAULTS, **config}
    if type(record_offset) is not int or record_offset < 88 or record_offset % 4:
        raise ValueError('invalid init record offset')
    image = bytearray(record_offset + RECORD_SIZE)
    for name, offset in NUMERIC_FIELDS.items():
        value = config[name]
        if type(value) is not int or not 0 <= value <= 65535: raise ValueError('invalid '+name)
        struct.pack_into('<H', image, record_offset+offset, value)
    for name, offset in [('site',4),('cpu_type',8)]:
        value=config[name]
        if type(value) is not int or not 0 <= value <= 0xffffffff: raise ValueError('invalid '+name)
        struct.pack_into('<I',image,record_offset+offset,value)
    if not 1 <= config['processes'] <= 65535 or not (3 <= config['paths'] <= 64 or (not config['ioman'] and config['paths']==0)) or not 1 <= config['time_slice'] <= 100:
        raise ValueError('unsupported process/path/time-slice limit')
    if not 2 <= config['max_signals'] <= 32: raise ValueError('unsupported max_signals')
    for name, value in dict(events=0,tick_rate=100,services=256,cpu_flags=0).items():
        if type(config[name]) is not int or config[name] != value: raise ValueError('unsupported '+name)
    if type(config['compat']) is not int or config['compat'] not in (0,1,4,5,8,9,12,13): raise ValueError('unsupported compat')
    image[record_offset+0x56] = config['compat']
    for name, offset in STRING_FIELDS.items():
        value=config[name]
        limit=31 if name in ('initial_program','ticker','rtc','ioman','accounting') else 127
        if not isinstance(value,str) or len(value)>limit or any(ord(c)<32 or ord(c)>126 for c in value):
            raise ValueError('invalid '+name)
        if not value and (name in ('initial_program','ticker') or (config['ioman'] and name in ('system_device','console'))):
            raise ValueError('empty '+name)
        if name in ('system_device','console') and value and not value.startswith('/'): raise ValueError('invalid '+name)
        if name in ('extensions','accounting','preio') and value: raise ValueError('unsupported '+name)
        if value:
            struct.pack_into('<I',image,record_offset+offset,len(image))
            image += value.encode('ascii')+b'\0'
    name_offset=len(image);image+=b'init\0'
    image+=bytes((-(len(image)+4))%16+4)
    struct.pack_into('<HHI',image,0,module_sync,FORMAT_REVISION,len(image))
    struct.pack_into('<I',image,12,name_offset)
    struct.pack_into('<HHHH',image,16,0x111,0x0c01,0xa000,1)
    struct.pack_into('<I',image,0x24,record_offset)
    return seal(image)
