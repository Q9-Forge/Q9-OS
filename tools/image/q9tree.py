#!/usr/bin/env python3
#--------------------------------------------------------------------------------------------------
# File:         q9tree.py
# Description:  Puts the /dd tree of a full Q9 image together on the host (SDK rule 3): the common
#               directories of the SDK (Q9/SYS, DEFS, ETC, LIB), the directories of the CPU family,
#               commands, compiler and further files given on the command line, a generated
#               SYS/errmsg (from include/q9errno.h) and manual pages SYS/MAN/<command> (from the
#               README.md of every Q9-Tools command). A name that two sources would write stops
#               the build. The result is a plain directory plus <out>.manifest with one line per
#               file: kind (x = program, t = text, b = binary, d = empty directory), place, size,
#               source. The image writers of the ports (68k/x86/ESP32 RBF disk, ARM64 DHF and RV64
#               RFM directory) take both.
# Owner:        afoe
# Version:      0.11
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-12| 0.10| Initial version                                                          | afoe
# 26-12-29| 0.11| Pages of further commands per tool directory, --man-first directories    | ada
#---------+-----+--------------------------------------------------------------------------+------
"""Usage: q9tree.py --out DIR --cpu 68K [--sdk DIR] [--cmds DIR]... [--cmds-qcc DIR]
                  [--put SRC:DEST]... [--man Q9-TOOLS] [--errno q9errno.h] [--mkdir PLACE]...
                  [--text-cr]"""
import argparse
import os
import re
import shutil
import sys
from pathlib import Path

# SDK directory -> place in the image, per CPU family (DOC/02_sdk_structure.md rule 3). The
# compiler expects its headers in /dd/DEFS/Q9 and its libraries in /dd/LIBS/Q9 (Q9-QCC qcc.c).
SDK_MAP = {
    '68K': [('Q9/SYS', 'SYS'), ('Q9/DEFS', 'DEFS'), ('Q9/ETC', 'ETC'), ('Q9/LIB', 'LIB'),
            ('Q9/68K/SYS', 'SYS'), ('Q9/68K/DEFS/QCC', 'DEFS/Q9'), ('Q9/68K/LIB', 'LIB'),
            ('Q9/68K/LIBS', 'LIBS/Q9')],
    'X86': [('Q9/SYS', 'SYS'), ('Q9/DEFS', 'DEFS'), ('Q9/ETC', 'ETC'), ('Q9/LIB', 'LIB'),
            ('Q9/X86/SYS', 'SYS'), ('Q9/X86/DEFS', 'DEFS'), ('Q9/X86/LIB', 'LIB')],
    'ARM64': [('Q9/SYS', 'SYS'), ('Q9/DEFS', 'DEFS'), ('Q9/ETC', 'ETC'), ('Q9/LIB', 'LIB')],
    'RISCV64': [('Q9/SYS', 'SYS'), ('Q9/DEFS', 'DEFS'), ('Q9/ETC', 'ETC'), ('Q9/LIB', 'LIB')],
    'ESP32': [('Q9/SYS', 'SYS'), ('Q9/DEFS', 'DEFS'), ('Q9/ETC', 'ETC'), ('Q9/LIB', 'LIB')],
}
SKIP = {'README.md', 'README_de.md', '.DS_Store', '.gitkeep'}


class Tree:
    """The /dd tree under construction: place -> (host file, source note)."""

    def __init__(self, out: Path, text_cr: bool = False):
        self.out = out
        self.text_cr = text_cr
        self.files = {}
        self.dirs = []

    def add(self, src: Path, place: str, note: str) -> None:
        place = place.strip('/')
        key = place.lower()  # RBF names are not case sensitive
        if key in self.files:
            old = self.files[key]
            raise SystemExit(f'FAIL  {place}: written twice ({old[1]} and {note})')
        self.files[key] = (place, src, note)

    def add_dir(self, src: Path, place: str, note: str) -> int:
        count = 0
        for root, dirs, names in os.walk(src):
            dirs.sort()
            for name in sorted(names):
                if name in SKIP or name.startswith('.'):
                    continue
                path = Path(root) / name
                rel = path.relative_to(src).as_posix()
                self.add(path, f'{place}/{rel}', note)
                count += 1
        return count

    def write(self) -> Path:
        if self.out.exists():
            shutil.rmtree(self.out)
        self.out.mkdir(parents=True)
        lines = []
        for place, src, note in sorted(self.files.values(), key=lambda v: v[0].lower()):
            dest = self.out / place
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(src, dest)
            data = dest.read_bytes()
            k = kind(place, data)
            if k == 't' and self.text_cr:  # OS-9 text: lines end with CR (ReadLn)
                data = data.replace(b'\r\n', b'\r').replace(b'\n', b'\r')
                dest.write_bytes(data)
            dest.chmod(0o755 if k == 'x' else 0o644)  # DHF checks execute access on the host mode
            lines.append(f'{k} {place} {len(data)} {note}')
        for place in self.dirs:
            (self.out / place).mkdir(parents=True, exist_ok=True)
            lines.append(f'd {place} 0 empty directory')
        manifest = self.out.parent / (self.out.name + '.manifest')
        manifest.write_text('\n'.join(lines) + '\n')
        return manifest


def kind(place: str, data: bytes) -> str:
    """x = program (commands directories), t = text, b = other binary data."""
    top = place.split('/')[0].upper()
    if top.startswith('CMDS'):
        return 'x'
    if b'\0' in data:
        return 'b'
    try:
        data.decode('utf-8')
    except UnicodeDecodeError:
        return 'b'
    return 't'


def errmsg(header: Path, out: Path) -> None:
    """SYS/errmsg: one line per error number of the Q9 kernel, "ggg:nnn NAME  text"."""
    rows = []
    for line in header.read_text().splitlines():
        m = re.match(r'#define\s+Q9_ERR_(\w+)\s+0x([0-9A-Fa-f]+)\s*/\*\s*(.*?)\s*\*/', line)
        if m and int(m.group(2), 16):
            rows.append((int(m.group(2), 16), m.group(1), m.group(3)))
    text = ['* Q9 error messages: group:number (decimal), name, text. Generated from',
            '* Q9-OS include/q9errno.h by tools/image/q9tree.py.']
    text += [f'{n >> 16:03d}:{n & 0xFFFF:03d} E${name:<8} {desc}' for n, name, desc in sorted(rows)]
    out.write_text('\n'.join(text) + '\n')


def clean_manpage(text: str, name: str) -> str:
    """Clean a README for man: drop '# Q<cmd>' prefix and language cross-links."""
    lines = text.splitlines()
    out = []
    skip_blank = False
    for i, line in enumerate(lines):
        if i == 0:
            m = re.match(r'^#\s+[Qq](' + re.escape(name) + r')(\b.*)$', line, re.I)
            if m:
                line = f'# {name}{m.group(2)}'
        if re.match(r'^\s*(German|English|Deutsche|Englische)\s+version\s*:', line, re.I) or \
           re.match(r'^\s*(Deutsche|Englische)\s+Version\s*:', line, re.I):
            skip_blank = True
            continue
        if skip_blank and line.strip() == '':
            skip_blank = False
            continue
        skip_blank = False
        out.append(line)
    return '\n'.join(out) + '\n'


def manpages(tools: Path, built: set, work: Path, tree: Tree, first=()) -> int:
    """SYS/MAN/<LANG>/<command>.<sec>: prefer <name>_EN.md / <name>_DE.md (via q9makefile).
    Directories in first are searched before Q9-Tools for <command>_EN.md / _DE.md (native
    commands whose page differs from the Q9-Tools one). A tool directory may also hold pages of
    further commands built from it (SYSTEM/power: halt_EN.md, reboot_EN.md ...)."""
    count = 0
    seen = set()

    def add_pages(name, man_en, man_de, origin):
        nonlocal count
        seen.add(name.lower())
        for lang, man in (('EN', man_en), ('DE', man_de)):
            if man is None:
                continue
            page = work / f'man_{lang.lower()}_{name}'
            page.write_text(clean_manpage(man.read_text(errors='replace'), name))
            tree.add(page, f'SYS/MAN/{lang}/{name}.1', f'{origin}/{man.name}')
            count += 1

    def extra_pages(directory, origin):
        for man in sorted(directory.glob('*_EN.md')) + sorted(directory.glob('*_DE.md')):
            name = man.name[:-6]
            if name.lower() not in built or name.lower() in seen:
                continue
            en, de = directory / f'{name}_EN.md', directory / f'{name}_DE.md'
            add_pages(name, en if en.exists() else None, de if de.exists() else None, origin)

    for directory in first:
        extra_pages(Path(directory), str(directory))
    for tool_dir in sorted(tools.glob('*/*')):
        if not tool_dir.is_dir() or tool_dir.name in ('common', 'manpages', 'bash_v1.12.10'):
            continue
        name = tool_dir.name
        section = '1'
        man_en = None
        man_de = None
        makefile = tool_dir / 'q9makefile'
        if makefile.exists():
            mk_text = makefile.read_text(errors='replace')
            m = re.search(r'^MODULE\s*=\s*(\S+)', mk_text, re.M)
            if m:
                name = m.group(1)
            m = re.search(r'^MAN_SECTION\s*=\s*(\S+)', mk_text, re.M)
            if m:
                section = m.group(1)
            m = re.search(r'^MAN_EN\s*=\s*(\S+)', mk_text, re.M)
            if m and (tool_dir / m.group(1)).exists():
                man_en = tool_dir / m.group(1)
            m = re.search(r'^MAN_DE\s*=\s*(\S+)', mk_text, re.M)
            if m and (tool_dir / m.group(1)).exists():
                man_de = tool_dir / m.group(1)
        if name.lower() not in built or name.lower() in seen:
            continue
        if man_en is None:
            for cand in (tool_dir / f'{name}_EN.md', tool_dir / 'README.md'):
                if cand.exists():
                    man_en = cand
                    break
        if man_de is None:
            for cand in (tool_dir / f'{name}_DE.md', tool_dir / 'README_de.md'):
                if cand.exists():
                    man_de = cand
                    break
        if man_en is None and man_de is None:
            continue
        seen.add(name.lower())
        if man_en is not None:
            page = work / f'man_en_{name}'
            page.write_text(clean_manpage(man_en.read_text(errors='replace'), name))
            tree.add(page, f'SYS/MAN/EN/{name}.{section}', f'{man_en.relative_to(tools.parent)}')
            count += 1
        if man_de is not None:
            page_de = work / f'man_de_{name}'
            page_de.write_text(clean_manpage(man_de.read_text(errors='replace'), name))
            tree.add(page_de, f'SYS/MAN/DE/{name}.{section}', f'{man_de.relative_to(tools.parent)}')
            count += 1
    for tool_dir in sorted(tools.glob('*/*')):
        if tool_dir.is_dir():
            extra_pages(tool_dir, str(tool_dir.relative_to(tools.parent)))
    # Also include manpages stored directly in Q9-OS/cmds/<name>/ (e.g. q9sh)
    os_cmds = Path(__file__).resolve().parents[2] / 'cmds'
    if os_cmds.is_dir():
        for cmd_dir in sorted(os_cmds.iterdir()):
            if not cmd_dir.is_dir():
                continue
            name = cmd_dir.name
            if name.lower() in seen:
                continue
            man_en = cmd_dir / f'{name}_EN.md'
            man_de = cmd_dir / f'{name}_DE.md'
            if not man_en.exists() and not man_de.exists():
                continue
            seen.add(name.lower())
            if man_en.exists():
                page = work / f'man_en_{name}'
                page.write_text(clean_manpage(man_en.read_text(errors='replace'), name))
                tree.add(page, f'SYS/MAN/EN/{name}.1', f'Q9-OS/cmds/{name}/{man_en.name}')
                count += 1
            if man_de.exists():
                page_de = work / f'man_de_{name}'
                page_de.write_text(clean_manpage(man_de.read_text(errors='replace'), name))
                tree.add(page_de, f'SYS/MAN/DE/{name}.1', f'Q9-OS/cmds/{name}/{man_de.name}')
                count += 1
    return count


def main() -> int:
    ap = argparse.ArgumentParser(description='Assemble the /dd tree of a full Q9 image.')
    ap.add_argument('--out', required=True, type=Path, help='output directory (replaced)')
    ap.add_argument('--cpu', required=True, choices=sorted(SDK_MAP), help='CPU family')
    ap.add_argument('--sdk', type=Path, default=os.environ.get('Q9SDK'), help='SDK root')
    ap.add_argument('--cmds', type=Path, action='append', default=[],
                    help='directory whose files go to /dd/CMDS')
    ap.add_argument('--cmds-qcc', type=Path, help='directory whose files go to /dd/CMDS_QCC')
    ap.add_argument('--put', action='append', default=[], metavar='SRC:DEST',
                    help='file or directory SRC to the place DEST (relative to /dd)')
    ap.add_argument('--man', type=Path, help='Q9-Tools root: README.md -> SYS/MAN/<command>')
    ap.add_argument('--man-first', type=Path, action='append', default=[],
                    help='directory with <command>_EN.md/_DE.md pages that take precedence')
    ap.add_argument('--errno', type=Path, help='q9errno.h -> SYS/errmsg')
    ap.add_argument('--text-cr', action='store_true',
                    help='text files with CR line ends (for RBF images written byte by byte)')
    ap.add_argument('--mkdir', action='append', default=[], metavar='PLACE',
                    help='empty directory PLACE (relative to /dd), e.g. CMDS_QCC')
    args = ap.parse_args()
    if args.sdk is None:
        raise SystemExit('FAIL  Q9SDK not set (--sdk)')

    tree = Tree(args.out, args.text_cr)
    work = args.out.parent / (args.out.name + '.work')
    if work.exists():
        shutil.rmtree(work)
    work.mkdir(parents=True)
    for sdk_dir, place in SDK_MAP[args.cpu]:
        src = args.sdk / sdk_dir
        if src.is_dir():
            n = tree.add_dir(src, place, f'SDK {sdk_dir}')
            print(f'  SDK {sdk_dir:<18} -> /dd/{place:<8} {n} files')
    for d in args.cmds:
        print(f'  {d} -> /dd/CMDS {tree.add_dir(d, "CMDS", str(d))} files')
    if args.cmds_qcc:
        print(f'  {args.cmds_qcc} -> /dd/CMDS_QCC '
              f'{tree.add_dir(args.cmds_qcc, "CMDS_QCC", str(args.cmds_qcc))} files')
    for item in args.put:
        src, _, dest = item.rpartition(':')
        src = Path(src)
        if src.is_dir():
            tree.add_dir(src, dest, str(src))
        else:
            tree.add(src, dest, str(src))
    if args.errno:
        errmsg(args.errno, work / 'errmsg')
        tree.add(work / 'errmsg', 'SYS/errmsg', f'generated from {args.errno.name}')
    if args.man:
        built = {p.split('/', 1)[1].lower() for p, _, _ in tree.files.values()
                 if p.upper().startswith('CMDS/')}
        print(f'  manual pages: {manpages(args.man, built, work, tree, args.man_first)}')
    for place in args.mkdir:
        tree.dirs.append(place.strip('/'))
    manifest = tree.write()
    shutil.rmtree(work)
    print(f'tree {args.out}: {len(tree.files)} files, manifest {manifest}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
