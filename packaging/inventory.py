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
sys.path[:0] = [str(root/'tools'), str(root/'kernel/ports/arm64'), str(root/'tools/image/x86'),
                str(tools/'ports/common')]
from q9build.bom import TARGETS, NETWORK_COMMANDS, expand
from q9_commands import commands, programs, esp32_programs
from system_image import DISK_COMMANDS, PI_DISK_COMMANDS
from procedures import module_loads
from distribution import SHARED, APPLICATIONS, PI_STARTUP, desktop


def resolve(target, wifi=False, full=False, ssh=False):
    spec = TARGETS[target]
    names = expand(target, 'commands', tools=commands(native=spec['abi']=='native'),
                   arm_programs=DISK_COMMANDS, pi_programs=PI_DISK_COMMANDS,
                   shared=SHARED, graphics=APPLICATIONS, pc=programs('pc'),
                   esp=esp32_programs())
    network = []
    modules = expand(target, 'modules') if 'modules' in spec else []
    if ssh:
        if target != 'x86-64-disk':
            raise ValueError('--ssh requires x86-64-disk')
        names.extend(expand(target, 'optional_commands'))
        modules.extend(expand(target, 'security'))
    if wifi:
        if target != 'pi400':
            raise ValueError('--wifi selects the optional Pi 400 SD networking build')
        network = expand(target, 'pi_network_boot')
        modules.extend(expand(target, 'pi_network'))
        names.extend(NETWORK_COMMANDS)
    if full:
        modules.extend(expand(target, 'audio'))
    files = ['CMDS/'+n for n in names] + ['MODULES/'+n for n in modules]
    files.extend(spec.get('resources', []))
    if spec.get('desktop'):
        files.extend(desktop(names))
    for item in (spec.get('bootfile', 'q9boot'), spec.get('loader'), spec['startup']):
        if item and item not in files:
            files.append(item)
    resident = ['kernel', *expand(target, 'boot', network=network)]
    if spec.get('split_recovery'):
        deferred = expand(target, 'deferred')
        if not set(deferred) <= set(resident):
            raise ValueError(f'{target} recovery build lacks deferred modules')
        resident = [n for n in resident if n not in deferred]
    duplicates = set(resident).intersection(names + modules)
    if duplicates:
        raise ValueError(f'{target} has duplicate boot and disk entries: {sorted(duplicates)}')
    return dict(target=target, media=spec['media'], abi=spec['abi'],
                resident=resident,
                files=files)


def startup_loads(result):
    target = result['target']
    if 'deferred' in TARGETS[target]:
        return module_loads('MODULES/'+n for n in expand(target,'deferred'))
    return module_loads(result['files'])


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
                from procedures import serial_command, startup
                dest.write_bytes(startup(before=startup_loads(result), after=PI_STARTUP, serial=serial_command(
                    Path(f).name for f in result['files'] if f.startswith('CMDS/'))))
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


def compare_files():
    """Report the declared layout, including commands bundled into a boot stream."""
    rows = {target: resolve(target) for target in TARGETS}
    disk = {t: {p[5:] for p in row['files'] if p.startswith('CMDS/')}
            for t, row in rows.items()}
    common = set.intersection(*(names for names in disk.values() if names))
    known = set.union(*disk.values())
    result = {}
    for target, row in rows.items():
        resident = set(row['resident'])
        result[target] = dict(
            optional_commands=expand(target, 'optional_commands') if 'optional_commands' in TARGETS[target] else [],
            missing_common_commands=sorted(common - disk[target] - resident),
            resident_commands=sorted(known & resident),
            duplicate_commands=sorted(disk[target] & resident),
            extra_disk_commands=sorted(disk[target] - common),
            disk_modules=[p[8:] for p in row['files'] if p.startswith('MODULES/')],
            other_files=[p for p in row['files'] if not p.startswith(('CMDS/', 'MODULES/'))],
            boot_order=row['resident'])
    return dict(common_disk_commands=sorted(common), targets=result)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('target', choices=['compare', 'audit', *TARGETS])
    parser.add_argument('--desktop', action='store_true', help='include Pi 400 sound modules')
    parser.add_argument('--package', type=Path, nargs=2, metavar=('BUILD', 'NEW_DD'),
                        help='assemble a Pi 400 distribution from a fresh SD build')
    parser.add_argument('--ssh', action='store_true', help='include native PC SSH programs and PTY modules')
    parser.add_argument('--wifi', action='store_true')
    parser.add_argument('--stage', type=Path, help='hash the selected files in a staged DD tree')
    args = parser.parse_args()
    if args.ssh and args.target != "x86-64-disk":
        parser.error("--ssh requires x86-64-disk")
    if args.target != 'pi400' and (args.desktop or args.package or args.wifi):
        parser.error('--desktop, --package and --wifi require pi400')
    if args.target == 'audit':
        if args.stage:
            parser.error('select one target for --stage')
        print(json.dumps(compare_files(), indent=2))
        return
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
    result = resolve(args.target, args.wifi, args.desktop, args.ssh)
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
            if path == 'q9boot' and args.target in ('pi400', 'pizero', 'x86-64-disk'):
                if boot_names(data) != result['resident']:
                    parser.error('boot module order differs from selected profile')
            if path == 'startup':
                if not data.startswith(startup_loads(result)):
                    parser.error('startup differs from selected module load order')
            if path.startswith('MODULES/'):
                if boot_names(data) != [file.name]:
                    parser.error(f'invalid I/O module {path}')
            if args.target == 'x86-64-disk' and (path == 'q9boot' or path.startswith(('CMDS/', 'MODULES/'))):
                from q9build.module_format import X86_64_MODULE_SYNC
                from boot_check import local_modules
                entries = local_modules(data, expected_sync=X86_64_MODULE_SYNC)
                if path != 'q9boot' and ([n for n, _ in entries] != [file.name] or
                        (entries[0][1] == 0x101) != path.startswith('CMDS/')):
                    parser.error(f'invalid module placement {path}')
            hashes[path] = dict(bytes=len(data), sha256=hashlib.sha256(data).hexdigest())
        result['files'] = hashes
        result['checkouts'] = {
            repo.name: subprocess.check_output(['git','rev-parse','HEAD'], cwd=repo, text=True).strip()
            for repo in (root, tools)}
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()
