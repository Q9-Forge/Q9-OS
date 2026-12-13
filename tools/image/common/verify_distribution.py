"""Check a graphical build against shared sources or compare two finished builds."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import struct
import sys
from zipfile import ZipFile

from distribution import ROOT, PC_ONLY, PC_STARTUP, PC_FILES, commands, desktop, manifest

sys.path.insert(0, str(ROOT/'tools'))
from q9_commands import commands as catalog, programs
from q9build.module_format import CRC_RESIDUE, FORMAT_REVISION, HEADER_SIZE, MODULE_SYNC, crc24
from sync_protocol import check_path

# Exceptions to the shared catalog. ABI-only commands come from Q9-Tools.
PI_EXTRAS = ('fault','probe','spin', *programs('native','pi400'))
PI_OPTIONS = {'cgfx','walk','solitaire'}
SYNC = {'pi400': MODULE_SYNC, 'pc': 0x4afc}


def read_stage(directory):
    names = json.loads((directory.parent/'distribution.json').read_text())
    for name in names:
        check_path(name)
    return [(name, (directory/name).read_bytes()) for name in names]


def read_archive(path):
    with ZipFile(path) as archive:
        return [(entry.filename, archive.read(entry)) for entry in archive.infolist()]


def check_command(target, name, data):
    if len(data) < HEADER_SIZE+4:
        raise ValueError(f'{target} truncated CMDS/{name}')
    sync, rev, size, offset, kind = struct.unpack_from('<HHI4xI2xH', data)
    if (sync!=SYNC[target] or rev!=FORMAT_REVISION or size!=len(data) or kind!=0x101
            or not HEADER_SIZE<=offset<size-4
            or not data.startswith(name.encode('ascii')+b'\0', offset)
            or crc24(data)!=CRC_RESIDUE):
        raise ValueError(f'{target} invalid module header, name or CRC in CMDS/{name}')


def check_names(label, actual, expected):
    missing = sorted(set(expected)-set(actual))
    unexpected = sorted(set(actual)-set(expected))
    if missing or unexpected:
        raise ValueError(f'{label} missing {missing}, unexpected {unexpected}')


def verify(target, entries, *, collection=False, options=(), selected=None):
    """Check actual output, including ABI-specific modules and generated records."""
    pi = target=='pi400'
    files = manifest(entries, boot=[])
    for path in files:
        check_path(path)
    names = set(commands(catalog(native=pi), extra=PI_EXTRAS if pi else PC_ONLY))
    expected = desktop(names, after=b'' if pi else PC_STARTUP)
    boot = {'q9boot'}
    if pi:
        boot.add('q9pi400.img')
    else:
        expected.update(PC_FILES)
    if collection:
        # Standalone SD builds have no dependency on Q9-Games.
        from game_package import GAME_COMMANDS, validate_agi
        from stories import validate as validate_story
        from game_scripts import allgames, gamestack, menu
        from wildbits import themes
        names.update(GAME_COMMANDS)
        if pi:
            if set(options)-PI_OPTIONS:
                raise ValueError('Unknown Pi game option')
            names.update({'q9demo', *options})
            if 'walk' in names:
                from games.walk.upstream import HASHES
                path = 'SYS/walk.ike'
                if hashlib.sha256(files.get(path,b'')).hexdigest()!=HASHES['sys/walk.ike']:
                    raise ValueError('Missing or incorrect '+path)
                expected[path] = files[path]
        games = sorted((path, data) for path,data in files.items() if path.startswith('GAMES/'))
        if not games or any(not data or not path.endswith(('.agi','.z3')) for path,data in games):
            raise ValueError('Missing or invalid GAMES selection')
        for path, data in games:
            validate = validate_agi if path.endswith('.agi') else validate_story
            validate(Path(path).stem, data)
        expected.update(themes())
        expected.update(games if selected is None else selected)
        expected['SCRIPTS/allgames'] = allgames(games)
        expected['SCRIPTS/games'] = menu(names, games)
        expected['SCRIPTS/gamestack'] = gamestack(len(games))
    required = set(expected) | boot | {'CMDS/'+name for name in names}
    check_names(target, files, required)
    for name in sorted(names):
        check_command(target, name, files['CMDS/'+name])
    for path in boot:
        if not files[path]:
            raise ValueError(f'{target} empty {path}')
    for path, source in expected.items():
        data = source.read_bytes() if isinstance(source, Path) else source
        if files[path]!=data:
            raise ValueError(f'{target} content mismatch in {path}')
    print(f'PASS {target} distribution ({len(names)} commands, {len(files)} files)')
    return files


def compare(pc, pi):
    """Only generated menu, startup, boot and executable bytes may differ."""
    def portable(path):
        return path.startswith(('GAMES/', 'SCRIPTS/', 'SYS/FONTS/', 'SYS/CURSORS/'))

    left = {p for p in pc if portable(p)}
    right = {p for p in pi if portable(p)}
    check_names('Pi compared with PC', right, left)
    for path in sorted(left-{'SCRIPTS/games'}):
        if pc[path]!=pi[path]:
            raise ValueError('Pi and PC differ in '+path)
    shared = {p for p in pc.keys() & pi.keys() if p.startswith('CMDS/')}
    print(f'PASS {len(shared)} shared commands, {len(left)-1} byte-identical resources and scripts')


def verify_collection(target, entries, selection, options=()):
    selected = [(path,src) for path,src in selection if path.startswith('GAMES/')]
    files = verify(target, entries, collection=True, options=options, selected=selected)
    peer = os.getenv('Q9_PEER_DISTRIBUTION')
    if peer:
        if target=='pc':
            compare(files, verify_pi(Path(peer)))
        else:
            compare(verify('pc', read_stage(Path(peer)), collection=True), files)


def verify_pi(path):
    entries = read_archive(path)
    options = {name for name in PI_OPTIONS if any(p=='CMDS/'+name for p,_ in entries)}
    return verify('pi400', entries, collection=True, options=options)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('pc', type=Path, help='PC dist directory')
    parser.add_argument('pi', type=Path, help='Pi 400 archive with the same game selection')
    args = parser.parse_args()
    sys.path.insert(0, str(Path(os.getenv('Q9_GAMES_ROOT', ROOT.parent/'Q9-Games')).resolve()))
    compare(verify('pc', read_stage(args.pc), collection=True), verify_pi(args.pi))


if __name__=='__main__':
    main()
