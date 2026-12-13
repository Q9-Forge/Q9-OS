"""Update the commands on an ESP32 with a fixed-address Q9Boot."""
from pathlib import Path
import sys
from sync_config import BLOCK_SIZE, COMMAND_LIMIT, COMMAND_ORIGIN
sys.path.insert(0, str(Path(__file__).resolve().parents[3]/'tools'))
from q9build.module_format import check_command
from common.serial_link import serial_link
from common.sync_protocol import checked_files, send_files


def commands(root):
    # Use the build's disk modules only. Resident modules stay in flash.
    files = []
    for path in sorted((root/'modules').glob('*.bin')):
        origin, name = path.stem.split('-', 1)
        if int(origin, 16) < COMMAND_ORIGIN:
            continue
        data = path.read_bytes()
        check_command("esp32", name, data, 0x5854)
        if (len(name) > 24 or name.lower().endswith(('.old', '.new')) or
                len(data) > COMMAND_LIMIT or data[72:76] != b'QXR1'):
            raise ValueError(f'Invalid ESP32 command {path}')
        files.append(('CMDS/'+name, data))
    if not files:
        raise ValueError(f'No ESP32 commands in {root}/modules')
    return checked_files(files)


def sync(link, files, reboot=False, report=print):
    link.send(b'ver\r')
    # Some USB bridges reset the board on open. Skip the boot prompt.
    link.wait(b'Q9-OS q9sh (shared shell)', 5)
    link.wait(b'q9$ ', 5)
    link.send(b'devs\r')
    if b'rbesp32' not in link.wait(b'q9$ ', 5):
        raise RuntimeError('Expected ESP32 flash on this port')
    link.send(b'ddsync\r')
    link.wait(b'Q9FIXED Q9SYNC1H', 10)
    sent, changed = send_files(link, files, lambda state, name, pos:
                               report(f'{state} {name} ({pos} bytes sent)'), block_size=BLOCK_SIZE)
    link.wait(b'q9$ ', 10)
    report(f'Verified {len(files)} commands. Updated {changed}. Sent {sent} content bytes.')
    if reboot:
        link.send(b'reboot\r')
        if b'Q9-OS/ESP32 q9sh ready' not in link.wait(b'q9$ ', 20):
            raise RuntimeError('ESP32 reboot unconfirmed')
        report('ESP32 q9sh ready')
    return sent, changed


def configure(ap):
    ap.add_argument('root', type=Path, nargs='?', default=Path(__file__).parent/'build')
    ap.add_argument('--port', required=True)
    ap.add_argument('--reboot', action='store_true')


def run(args):
    files = commands(args.root)
    with serial_link(args.port) as link:
        sync(link, files, args.reboot)
