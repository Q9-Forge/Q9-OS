"""Send only changed distribution files to the dedicated Q9 volume over COM1."""
import json
import os
import re
import sys
from pathlib import Path
import termios
import tty
from serial_install import Link, reboot
from boot_check import check_boot

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from common.sync_protocol import check_path, checked_files, frame, send_files

def begin_sync(link, boot):
    link.send(b'/ram/CMDS/ddsync\r' if boot else b'ddsync\r')
    hello = link.wait(b'Q9SYNC1H', 12)
    if not boot or hello.endswith(b'Q9SLOTS Q9SYNC1H'):
        return True
    # End an older receiver's session without sending any file headers.
    link.send(frame(bytes(108)))
    link.wait(b'q9$ ', 15)
    return False


def upgrade_receiver(link, files, report):
    # An existing installation may resolve ddsync by module name to the
    # disk copy even with an absolute recovery path. Upgrade just that
    # command, only if it matches the installed USB bank, then recheck.
    receiver = next((data for name, data in files if name.lower() == 'cmds/ddsync'), None)
    if not receiver or b'Q9SLOTS Q9SYNC1' not in receiver:
        raise RuntimeError('Use a full distribution with the new CMDS/ddsync and matching USB bank')
    link.send(b'ident -q /ram/CMDS/ddsync\r')
    result = link.wait(b'q9$ ', 15)
    match = re.search(rb'\$([0-9a-fA-F]{6})\s+\.\s+ddsync(?:\r|\n)', result)
    if not match or int(match[1], 16) != int.from_bytes(receiver[-3:], 'big'):
        raise RuntimeError('Install the matching USB bank with serial_install.py before syncing q9boot')
    report('Upgrading the disk receiver before bootfile transfer.')
    return sync(link, [('CMDS/ddsync', receiver)], report)


def sync(link, files, report=print):
    files = checked_files(files)
    boot = any(name.lower() == 'q9boot' for name, _ in files)
    total = 0
    if not begin_sync(link, boot):
        total = upgrade_receiver(link, files, report)
        if not begin_sync(link, True):
            raise RuntimeError('Receiver upgrade did not take effect. No bootfile was sent.')
    sent, _ = send_files(link, files, lambda state, name, pos:
                         report(f'{state} {name} ({pos} bytes sent)'))
    total += sent
    link.wait(b'q9$ ',15)
    report(f'Verified files. Sent {total} content bytes.')
    return total

def tree(root):
    index = root.parent/'distribution.json'
    if root.name=='dist' and index.is_file():
        # The build owns these paths. Ignore unrelated files left in the stage.
        names = json.loads(index.read_text())
        for name in names:
            check_path(name)
        paths = sorted(root/name for name in names)
    else:
        paths = sorted(p for p in root.rglob('*') if p.is_file())
    # Commit the bootfile after the programs it needs, then publish readiness.
    order = {'q9boot': 1, 'sys/q9ready': 2}
    paths.sort(key=lambda p:order.get(p.relative_to(root).as_posix().lower(), 0))
    for path in paths:
        yield path.relative_to(root).as_posix(),path.read_bytes()

def configure(ap):
    ap.add_argument('root',type=Path)
    ap.add_argument('--port',required=True)
    ap.add_argument('--reboot',action='store_true',help='reboot after verification and wait for q9sh')


def run(args):
    if not args.root.is_dir():
        raise ValueError('missing distribution directory')
    fd=os.open(args.port,os.O_RDWR|os.O_NONBLOCK|os.O_NOCTTY)
    saved=termios.tcgetattr(fd)
    try:
        tty.setraw(fd)
        attrs=termios.tcgetattr(fd)
        attrs[2]=termios.CLOCAL|termios.CREAD|termios.CS8
        attrs[4]=attrs[5]=termios.B115200
        termios.tcsetattr(fd,termios.TCSAFLUSH,attrs)
        link=Link(fd,fd)
        link.send(b'ver\r')
        if b'Q9-OS q9sh' not in link.wait(b'q9$ ',5):
            raise RuntimeError('Expected Q9 shell')
        # Pin the exact bytes checked here for the subsequent transfer.
        files = list(tree(args.root))
        candidates = [data for name, data in files if name.lower() == 'q9boot']
        if len(candidates) > 1:
            raise SystemExit('Multiple q9boot files in the distribution root')
        candidate = candidates[0] if candidates else None
        if candidate is not None or args.reboot:
            try:
                count = check_boot(link, candidate)
            except ValueError as exc:
                raise SystemExit(f'Update stopped before transfer. {exc}') from exc
            print(f'USB and SATA boot inventories match ({count} modules).')
        try:
            sync(link,files)
        except (RuntimeError, ValueError) as exc:
            raise SystemExit(f'Update stopped. {exc}') from exc
        if args.reboot:
            reboot(link)
            log = link.wait(b'q9$ ',90)
            if b'Q9-OS/x86 q9sh ready' not in log:
                raise RuntimeError('Did not see q9sh after reboot')
            for line in log.splitlines():
                if line.startswith((b'Q9Boot: ', b'Q9X: USB ')):
                    print(line.decode(errors='replace'))
            if b'Q9Boot: SATA /q9/q9boot.old' in log.splitlines():
                raise SystemExit('Booted the backup q9boot.old. Repair the primary before retrying.')
            if b'Q9Boot: SATA /q9/q9boot' not in log.splitlines():
                raise SystemExit('SATA boot unconfirmed. Check the recovery boot log above.')
            link.send(b'pwd\r')
            print(link.wait(b'q9$ ',10).decode(errors='replace'))
    finally:
        termios.tcsetattr(fd,termios.TCSANOW,saved)
        os.close(fd)

# Older launchers use this path directly. Keep argument handling in ddsync.
if __name__ == '__main__':
    from ddsync import main
    sys.argv.insert(1, 'pc')
    main()
