"""Q9 LP64 descriptor encoding using documented dd_com/SCF field organization.
Native extension and map-type values are Q9 assignments, not a verified ARM ABI.
"""
import re
import struct
from .module_format import MODULE_SYNC, FORMAT_REVISION, seal

# The terminal at the other end of a connection places tabs itself.
REMOTE_TABS = {'pd_tabch': 0, 'pd_tabsiz': 0}

BLOCK_MANAGER_VOLUME = 0xffffffff  # Q9_BLOCK_MANAGER_VOLUME, already sliced by driver

def build_block_descriptor(config, module_sync=MODULE_SYNC):
    if set(config)-{'port'}!={'name','manager','driver','partition','mode'}: raise ValueError('invalid block descriptor keys')
    port=config.get('port',0)
    if type(port) is not int or not 0<=port<=0xffffffff: raise ValueError('invalid block port')
    for key in ('name','manager','driver'):
        if not isinstance(config[key],str) or not re.fullmatch('[a-z][a-z0-9]{0,30}',config[key]): raise ValueError('invalid '+key)
    if type(config['partition']) is not int or config['partition'] not in (1,2,3,4,BLOCK_MANAGER_VOLUME): raise ValueError('invalid partition')
    if type(config['mode']) is not int or not 1<=config['mode']<=3: raise ValueError('invalid mode')
    return _local_descriptor(config, module_sync, 1)

def _local_descriptor(config, module_sync, kind):
    entry=88;image=bytearray(entry+72)
    manager=len(image);image+=config['manager'].encode()+b'\0'
    driver=len(image);image+=config['driver'].encode()+b'\0'
    name=len(image);image+=config['name'].encode()+b'\0'
    struct.pack_into('<QHHHHIIHH',image,entry,config.get('port',0),0,40,kind,config['mode'],manager,driver,3,0)
    struct.pack_into('<8I',image,entry+40,3,72,config['partition'],0,0,0,0,0)
    struct.pack_into('<HHI',image,0,module_sync,FORMAT_REVISION,0)
    struct.pack_into('<I',image,12,name)
    struct.pack_into('<HHHH',image,16,0x111,0xf01,0x8000,1)
    struct.pack_into('<I',image,36,entry)
    image+=bytes((-(len(image)+4))%16+4)
    return seal(image)


def build_local_descriptor(name, manager, driver, module_sync=MODULE_SYNC):
    """Non-volume file manager with a resident driver and polling."""
    for value in (name, manager, driver):
        if not re.fullmatch('[a-z][a-z0-9]{0,30}',value):
            raise ValueError('invalid local module name')
    return _local_descriptor(dict(name=name,manager=manager,driver=driver,mode=3,partition=0),
                             module_sync,0x8001)


def scf_options(config):
    if config['path_options'] == 'console':
        from pathlib import Path
        import json
        defaults = Path(__file__).resolve().parents[2]/'manager/scf/scf_common/console.json'
        config = {**json.loads(defaults.read_text()), **{k:v for k,v in config.items() if k!='path_options'}}
    opts = {**config['path_options'], **config.get('path_changes', {})}
    fields = ['pd_eorch', 'pd_eofch', 'pd_tabch', 'pd_bellch', 'pd_bspch', 'pd_case', 'pd_backsp',
              'pd_delete', 'pd_echo', 'pd_alf', 'pd_pause', 'pd_insm', 'pd_nulls', 'pd_page', 'pd_tabsiz']
    if set(opts) - set(fields) - {'mapping'}: raise ValueError('unknown SCF option')
    path = bytearray(560)
    struct.pack_into('<H', path, 0, len(path))
    for index, field in enumerate(fields):
        value = opts.get(field, 0)
        if type(value) is not int or not 0 <= value <= 255: raise ValueError('invalid '+field)
        path[520+index] = value
    if not 1 <= path[520] <= 31 or path[521] > 31: raise ValueError('invalid EOR/EOF')
    if opts.get('pd_pause', 0): raise ValueError('unsupported SCF option')
    if path[522] > 31 or path[522] == path[520]: raise ValueError('invalid tab character')
    # Descriptor encodings follow the same public constants as SCF and tmode.
    from pathlib import Path
    import re
    header = Path(__file__).resolve().parents[2]/'include/q9scf_fields.h'
    codes = {name.lower(): int(value) for name, value in
             re.findall(r'^#define Q9A_EDIT_([A-Z]+) (\d+)U$', header.read_text(), re.M)}
    for char, operation in opts.get('mapping', {}).items():
        char = int(char)
        if not 1 <= char <= 31 and char != 127: raise ValueError('invalid mapped character')
        index = 31 if char == 127 else char-1
        if operation not in codes and operation not in ("ignore", "pass"):
            raise ValueError("unknown editing function")
        kind, code = (0, 0) if operation == 'ignore' else (1, 0) if operation == 'pass' else (2, codes[operation])
        struct.pack_into('<HHIQ', path, 8+16*index, kind, code, 0, 0)
    eor_type, eor_code = struct.unpack_from('<HH', path, 8+16*(path[520]-1))
    if (eor_type, eor_code) != (2, codes['endorec']): raise ValueError('EOR must map to endorec')
    unit = bytearray(26)
    struct.pack_into('<H', unit, 0, len(unit)); unit[13] = 1; unit[14] = 8
    lu = config.get('logical_unit_options', {})
    if set(lu) - {'v_intr', 'v_quit'}: raise ValueError('unsupported logical unit option')
    for key, offset in [('v_intr', 6), ('v_quit', 7)]:
        value = lu.get(key, 0)
        if type(value) is not int or not 0 <= value <= 31: raise ValueError('invalid '+key)
        unit[offset] = value
    if unit[6] and unit[6] == unit[7]: raise ValueError('conflicting keyboard signals')
    return path, unit


def build_descriptor(config, module_sync=MODULE_SYNC):
    keys = {'name', 'manager', 'driver', 'port', 'irq', 'mode', 'baud', 'clock', 'path_options'}
    if set(config) - {'logical_unit_options','path_changes','bindings','window','candidates'} != keys: raise ValueError('invalid descriptor keys')
    for field in ('name', 'manager', 'driver'):
        if not isinstance(config[field], str) or not re.fullmatch('[a-z][a-z0-9]{0,30}', config[field]):
            raise ValueError('descriptor module names must be lowercase')
    for field, maximum in [('port', 2**64-1), ('irq', 1023), ('mode', 3), ('baud', 4_000_000), ('clock', 2**32-1)]:
        minimum=0 if field!='mode' and config.get('bindings') else 1
        if type(config[field]) is not int or not minimum <= config[field] <= maximum: raise ValueError('invalid '+field)
    path, unit = scf_options(config)
    # dd_com LP64 (32), scf_desc tail (8), native configuration extension (32).
    entry = 88; path_offset = entry+72; unit_offset = path_offset+len(path)
    image = bytearray(entry+72) + path + unit
    manager_offset = len(image); image += config['manager'].encode()+b'\0'
    driver_offset = len(image); image += config['driver'].encode()+b'\0'
    bindings = config.get('bindings', {})
    roles = ('input','output','mirror','control')
    if not isinstance(bindings,dict) or set(bindings)-set(roles): raise ValueError('invalid console bindings')
    records=[]
    for role in roles:
        binding=bindings.get(role)
        if binding is None: records.append((0,0)); continue
        if not isinstance(binding,dict) or set(binding)-{'module','memory_limit'} or 'module' not in binding:
            raise ValueError('invalid binding')
        if not re.fullmatch('[a-z][a-z0-9]{0,30}',binding['module']): raise ValueError('invalid bound module')
        limit=binding.get('memory_limit',0)
        if type(limit) is not int or limit<0 or limit>2**64-1: raise ValueError('invalid memory limit')
        offset=len(image); image+=binding['module'].encode()+b'\0';records.append((offset,limit))
    window=config.get('window')
    if 'window' in config:
        fields=('type','x','y','width','height','fg','bg','border','font','pointer')
        if not bindings or not isinstance(window,dict) or set(window)!=set(fields):
            raise ValueError('invalid window record')
        values=[window[f] for f in fields]
        if any(type(v) is not int or not 0<=v<=limit for v,limit in
               zip(values,(255,127,47,128,48,15,15,15,65535,65535))):
            raise ValueError('invalid window field')
        t,x,y,w,h=values[:5]
        if not (t==255 and w>=4 and h>=3 and x+w<=128 and y+h<=48 or
                t in (1,2) and (x,y,w,h)==(0,0,40*t,24)):
            raise ValueError('invalid default window geometry')
    if 'candidates' in config:
        names=config['candidates']
        if (not isinstance(names,list) or not 1<=len(names)<=32 or window or
            any(not isinstance(n,str) or not re.fullmatch('[a-z][a-z0-9]{0,30}',n)
                or n==config['name'] for n in names) or len(set(names))!=len(names)):
            raise ValueError('invalid SCF candidates')
        struct.pack_into('<II',image,entry+28,len(image),len(names))
        for n in names: image+=n.encode()+b'\0'
    binding_offset=0
    if bindings:
        if not ('input' in bindings or 'mirror' in bindings) or not ('output' in bindings or 'mirror' in bindings):
            raise ValueError('console needs input and output bindings')
        image+=bytes(-len(image)%8);binding_offset=len(image)
        image+=struct.pack('<II',2 if window else 1,4)
        for offset,limit in records: image+=struct.pack('<IIQ',offset,0,limit)
    if window: image+=struct.pack('<8BHH',*values)
    name_offset = len(image); image += config['name'].encode()+b'\0'
    struct.pack_into('<QHHHHIIHH', image, entry, config['port'], 0, 832, 0, config['mode'], manager_offset, driver_offset, 1, 0)
    struct.pack_into('<8I', image, entry+40, 1, 72, path_offset, unit_offset, config['irq'], config['baud'], config['clock'], binding_offset)
    struct.pack_into('<HHI', image, 0, module_sync, FORMAT_REVISION, 0)
    struct.pack_into('<I', image, 12, name_offset)
    struct.pack_into('<HHHH', image, 16, 0x111, 0x0f01, 0x8000, 1)
    struct.pack_into('<I', image, 36, entry)
    image += bytes((-(len(image)+4)) % 16+4)
    return seal(image)


def build_remote_descriptor(config, module_sync=MODULE_SYNC):
    keys = {'name','manager','driver','root','port','slots','stride','timeout_ms','mode'}
    if set(config) not in (keys, keys | {'clock'}): raise ValueError('invalid remote descriptor keys')
    for field in ('name','manager','driver'):
        if not isinstance(config[field],str) or not re.fullmatch('[a-z][a-z0-9]{0,30}',config[field]): raise ValueError('invalid '+field)
    if not isinstance(config['root'],str) or not re.fullmatch('/[A-Za-z][A-Za-z0-9]{0,30}',config['root']): raise ValueError('invalid host device root')
    for field, maximum in [('port',2**64-1),('slots',32),('stride',4096),('timeout_ms',5000),('mode',3)]:
        if type(config[field]) is not int or not 0 < config[field] <= maximum: raise ValueError('invalid '+field)
    clock = config.get('clock',0)
    if type(clock) is not int or not 0 <= clock <= 2**32-1: raise ValueError('invalid clock')
    entry=88; image=bytearray(entry+72)
    manager=len(image);image+=config['manager'].encode()+b'\0'
    driver=len(image);image+=config['driver'].encode()+b'\0'
    root=len(image);image+=config['root'].encode()+b'\0'
    name=len(image);image+=config['name'].encode()+b'\0'
    struct.pack_into('<QHHHHIIHH',image,entry,config['port'],0,40,0x8000,config['mode'],manager,driver,2,0)
    struct.pack_into('<8I',image,entry+40,2,72,root,0,clock,config['timeout_ms'],config['slots'],config['stride'])
    struct.pack_into('<HHI',image,0,module_sync,FORMAT_REVISION,0)
    struct.pack_into('<I',image,12,name)
    struct.pack_into('<HHHH',image,16,0x111,0x0f01,0x8000,1)
    struct.pack_into('<I',image,36,entry)
    image+=bytes((-(len(image)+4))%16+4)
    return seal(image)


def build_pipe_descriptor(config):
    if set(config)!={'name','manager','capacity'}: raise ValueError('invalid pipe descriptor keys')
    for field in ('name','manager'):
        if not isinstance(config[field],str) or not re.fullmatch('[a-z][a-z0-9]{0,30}',config[field]):
            raise ValueError('invalid pipe '+field)
    if type(config['capacity']) is not int or not 64<=config['capacity']<=65536:
        raise ValueError('invalid pipe buffer capacity')
    entry=88;image=bytearray(entry+72)
    manager=len(image);image+=config['manager'].encode()+b'\0'
    name=len(image);image+=config['name'].encode()+b'\0'
    struct.pack_into('<QHHHHIIHH',image,entry,0,0,0,2,3,manager,0,3,0)
    struct.pack_into('<8I',image,entry+40,1,72,config['capacity'],0,0,0,0,0)
    struct.pack_into('<HHI',image,0,MODULE_SYNC,FORMAT_REVISION,0)
    struct.pack_into('<I',image,12,name)
    struct.pack_into('<HHHH',image,16,0x111,0x0f01,0x8000,1)
    struct.pack_into('<I',image,36,entry)
    image+=bytes((-(len(image)+4))%16+4)
    return seal(image)


def build_sound_descriptor(driver, module_sync=MODULE_SYNC):
    """Write-only PCM device, with a mixer shared by all open paths."""
    if driver not in ('sndnull', 'sndpi', 'sndhda'):
        raise ValueError('invalid sound driver')
    entry = 88
    image = bytearray(entry + 72)
    manager = len(image)
    image += b'sndfm\0'
    mixer = len(image)
    image += b'sndmix\0'
    sink = len(image)
    image += driver.encode('ascii') + b'\0'
    name = len(image)
    image += b'snd\0'
    struct.pack_into('<QHHHHIIHH', image, entry, 0, 0, 0, 3, 4, manager, sink, 2, 0)
    struct.pack_into('<III', image, entry + 40, 1, 72, mixer)
    struct.pack_into('<HHI', image, 0, module_sync, FORMAT_REVISION, 0)
    struct.pack_into('<I', image, 12, name)
    struct.pack_into('<HHHH', image, 16, 0x111, 0x0f01, 0x8000, 1)
    struct.pack_into('<I', image, 36, entry)
    image += bytes((-(len(image)+4)) % 16 + 4)
    return seal(image)


BOOT_WINDOW_UNITS = range(2, 8)


def window_selector(console, driver='scwin'):
    """Bind the selector to a window driver, never to the serial UART."""
    selector = dict(console, name='w', driver=driver, port=255, irq=0, baud=0, clock=0,
                    bindings={'input': {'module': 'winman'}, 'output': {'module': 'winman'}},
                    candidates=[f'w{n}' for n in BOOT_WINDOW_UNITS])
    selector.pop('window', None)
    return selector
