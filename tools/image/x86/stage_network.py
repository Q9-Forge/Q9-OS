"""Keep the base PC loader contract and stage optional modules on the volume."""
from pathlib import Path
import sys

from boot_check import local_modules
from q9build.bom import expand


def stage(build, dest):
    data = (build/'q9boot').read_bytes()
    resident = bytearray()
    names = local_modules(data)
    modules = expand('x86','pc_net')
    commands = ['netstart', *expand('x86','pc_clients')]
    if any(name == 'pcrng' for name, _ in names):
        modules += expand('x86','pc_ssh')
        commands += expand('x86','ssh')
    files = {}
    for name, _ in names:
        size = int.from_bytes(data[4:8], 'little')
        if name in modules:
            files['MODULES/'+name] = data[:size]
        else:
            resident.extend(data[:size])
        data = data[size:]
    if list(files) != ['MODULES/'+name for name in modules]:
        raise ValueError('unexpected network module inventory')
    if [n for n, _ in local_modules(resident)] != ['kernel', *expand('x86','boot')]:
        raise ValueError('unexpected resident PC module inventory')
    procedure = b''.join(f'load -d /dd/{path}\r'.encode('ascii') for path in files)
    for name in commands:
        files['CMDS/'+name] = (build/'cmds'/name).read_bytes()
    files['q9boot'] = resident
    dest.mkdir(parents=True, exist_ok=False)
    for path, content in files.items():
        (dest/path).parent.mkdir(exist_ok=True)
        (dest/path).write_bytes(content)
    return procedure + b'netstart\r'


if __name__ == '__main__':
    sys.stdout.buffer.write(stage(Path(sys.argv[1]), Path(sys.argv[2])))
