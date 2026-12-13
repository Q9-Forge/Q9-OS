"""Stage managed commands and procedures for Q9 disk and RFM images."""
import json
from pathlib import Path
import shutil


def _names(entries):
    names = tuple(entries)
    for name in names:
        if not isinstance(name, str) or not name or name in ('.', '..') or Path(name).name != name:
            raise ValueError(f'Invalid image entry {name!r}')
    return names


def _update(destination, entries, source, manifest=None):
    names = _names(entries)
    destination.mkdir(parents=True, exist_ok=True)
    if manifest and manifest.is_file():
        previous = _names(json.loads(manifest.read_text()))
        for name in set(previous) - set(names):
            (destination / name).unlink(missing_ok=True)
    for name in names:
        target = destination / name
        content = source(name)
        if isinstance(content, bytes):
            target.write_bytes(content)
        else:
            shutil.copyfile(content, target)
        target.chmod(0o755)
    if manifest:
        manifest.write_text(json.dumps(names, indent=2) + '\n')


def stage(build, names, procedures=None):
    build = Path(build)
    image = build / 'rootfs'
    names = _names(names)
    if procedures is not None and set(names).intersection(procedures):
        raise ValueError('Duplicate command and procedure')
    _update(image/'DD/CMDS', names, lambda name: build/'modules'/(name+'.mod'),
            image/'commands.json')
    if procedures is not None:
        _update(image/'DD/SCRIPTS', procedures, procedures.__getitem__, image/'scripts.json')


def install(build, share, *, scripts=False, track_commands=False):
    image = Path(build) / 'rootfs'
    share = Path(share)
    for folder, manifest in [('CMDS','commands.json'), ('SCRIPTS','scripts.json')]:
        if folder == 'SCRIPTS' and not scripts:
            continue
        entries = json.loads((image / manifest).read_text())
        managed = share/'.q9-commands.json' if track_commands and folder == 'CMDS' else None
        _update(share/'DD'/folder, entries, lambda name: image/'DD'/folder/name, managed)
