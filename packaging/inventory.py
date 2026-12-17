"""Print the target BOM or compare the standard distributions."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile
import sys

root = Path(__file__).resolve().parents[1]
tools = Path(os.getenv('Q9_TOOLS_ROOT', root.parent/'Q9-Tools')).resolve()
sys.path[:0] = [str(root/'tools'), str(root/'kernel/ports/arm64'),
                str(tools/'ports/common')]
from q9build.bom import TARGETS, NETWORK_COMMANDS, expand
from q9_commands import commands, programs, esp32_programs
from system_image import DISK_COMMANDS, PI_DISK_COMMANDS
from distribution import SHARED, APPLICATIONS, desktop


def resolve(target, wifi=False, full=False):
    spec = TARGETS[target]
    names = expand(target, 'commands', tools=commands(native=spec['abi']=='native'),
                   arm_programs=DISK_COMMANDS, pi_programs=PI_DISK_COMMANDS,
                   shared=SHARED, graphics=APPLICATIONS, pc=programs('pc'),
                   esp=esp32_programs())
    network = []
    modules = expand(target, 'modules') if 'modules' in spec else []
    if wifi:
        if target != 'pi400':
            raise ValueError('--wifi selects the optional Pi 400 SD networking build')
        network = expand(target, 'pi_network_boot')
        modules.extend(expand(target, 'pi_network'))
        names.extend(NETWORK_COMMANDS)
    if full:
        modules.extend(expand(target, 'pi_audio'))
    files = ['CMDS/'+n for n in names] + ['MODULES/'+n for n in modules]
    files.extend(spec.get('resources', []))
    if spec.get('desktop'):
        files.extend(desktop(names))
    for item in (spec.get('bootfile', 'q9boot'), spec.get('loader'), spec['startup']):
        if item and item not in files:
            files.append(item)
    return dict(target=target, media=spec['media'], abi=spec['abi'],
                resident=['kernel', *expand(target, 'boot', network=network)],
                files=files)


def module_loads(files):
    return b''.join(f'load -d /dd/{path}\r'.encode('ascii')
                    for path in files if path.startswith('MODULES/'))


def package_pi400(build, output, result):
    """Select only declared files. Never copy the developer's whole DD tree."""
    from tools_build_bootfile import boot_bytes
    if output.exists():
        raise ValueError('package destination already exists')
    selected = result['resident'][1:]
    built = json.loads((build/'bootmodules.json').read_text())
    disk_modules = [f for f in result['files'] if f.startswith('MODULES/')]
    if not set(selected + [Path(f).name for f in disk_modules]).issubset(built):
        raise ValueError('build lacks selected boot modules')
    boot = boot_bytes(build, selected)
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        tree = Path(tmp)/'DD'
        for name in result['files']:
            dest = tree/name
            dest.parent.mkdir(parents=True, exist_ok=True)
            if name == 'q9boot':
                dest.write_bytes(boot)
            elif name == 'startup':
                from procedures import startup
                dest.write_bytes(startup(before=module_loads(disk_modules)))
            elif name.startswith('MODULES/'):
                dest.write_bytes((build/'modules'/(dest.name+'.mod')).read_bytes())
            else:
                dest.write_bytes((build/'rootfs/DD'/name).read_bytes())
        tree.rename(output)


def boot_names(data):
    from q9build.module_format import HEADER_SIZE, CRC_RESIDUE, crc24
    names = []
    while data:
        size = int.from_bytes(data[4:8], 'little')
        offset = int.from_bytes(data[12:16], 'little')
        if not HEADER_SIZE <= offset < size <= len(data) or crc24(data[:size]) != CRC_RESIDUE:
            raise ValueError('invalid boot module')
        names.append(data[offset:data.index(b'\0', offset, size)].decode('ascii'))
        data = data[size:]
    return names


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('target', choices=['compare', *TARGETS])
    parser.add_argument('--desktop', action='store_true', help='include Pi 400 sound modules')
    parser.add_argument('--package', type=Path, nargs=2, metavar=('BUILD', 'NEW_DD'),
                        help='assemble a Pi 400 distribution from a fresh SD build')
    parser.add_argument('--wifi', action='store_true')
    parser.add_argument('--stage', type=Path, help='hash the selected files in a staged DD tree')
    args = parser.parse_args()
    if args.target != 'pi400' and (args.desktop or args.package or args.wifi):
        parser.error('--desktop, --package and --wifi require pi400')
    if args.target == 'compare':
        if args.stage or args.wifi:
            parser.error('select one target for --stage or --wifi')
        print('target       resident   CMDS   MODULES   other')
        for target in TARGETS:
            item = resolve(target)
            files = item['files']
            c, m = [sum(f.startswith(d) for f in files) for d in ('CMDS/', 'MODULES/')]
            print(f"{target:12} {len(item['resident']):8} {c:6} {m:9} {len(files)-c-m:7}")
        return
    result = resolve(args.target, args.wifi, args.desktop)
    if args.package:
        if args.stage:
            parser.error('choose --package or --stage')
        build, args.stage = args.package
        package_pi400(build, args.stage, result)
    if args.stage:
        hashes = {}
        for path in result['files']:
            file = args.stage/path
            if not file.is_file():
                parser.error(f'missing staged file {path}')
            data = file.read_bytes()
            if path == 'q9boot' and args.target in ('pi400', 'pizero'):
                if boot_names(data) != result['resident']:
                    parser.error('boot module order differs from selected profile')
            if args.target == 'pi400' and path == 'startup':
                if not data.startswith(module_loads(result['files'])):
                    parser.error('startup differs from selected module load order')
            if args.target == 'pi400' and path.startswith('MODULES/'):
                if boot_names(data) != [file.name]:
                    parser.error(f'invalid I/O module {path}')
            hashes[path] = dict(bytes=len(data), sha256=hashlib.sha256(data).hexdigest())
        result['files'] = hashes
        result['checkouts'] = {
            repo.name: subprocess.check_output(['git','rev-parse','HEAD'], cwd=repo, text=True).strip()
            for repo in (root, tools)}
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()
