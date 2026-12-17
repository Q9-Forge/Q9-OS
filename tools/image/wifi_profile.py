"""Offline SD enrollment on a verified Zero volume using a local terminal."""
import hashlib
import os
import struct
import zlib
from pathlib import Path

RELATIVE = Path('Q9LOCAL/ZERO.PMK')


def encode(ssid: bytes, phrase: bytes) -> bytes:
    if not 1 <= len(ssid) <= 32 or not 8 <= len(phrase) <= 63:
        raise ValueError('Invalid WPA2 input length')
    if any(x < 32 or x > 126 for x in phrase):
        raise ValueError('Expected a printable ASCII passphrase')
    key = hashlib.pbkdf2_hmac('sha1', phrase, ssid, 4096, 32)
    record = struct.pack('<8sB32s32s', b'Q9PMK001', len(ssid), ssid, key)
    return record + struct.pack('<I', zlib.crc32(record))


def create(root: Path, ssid: bytes, phrase: bytes) -> None:
    """One explicit create on a previously verified volume. Never replace a profile."""
    record = encode(ssid, phrase)
    if not (root / 'ZERO/q9boot').is_file() or not (root / 'q9zero.img').is_file():
        raise ValueError('Expected the shared Zero boot layout')
    directory = root / RELATIVE.parent
    directory.mkdir(exist_ok=True, mode=0o700)
    fd = os.open(directory, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW)
    try:
        flags = os.O_CREAT | os.O_EXCL | os.O_RDWR | os.O_NOFOLLOW
        with os.fdopen(os.open(RELATIVE.name, flags, 0o600, dir_fd=fd), 'w+b') as f:
            f.write(record)
            f.flush()
            os.fsync(f.fileno())
            f.seek(0)
            if f.read() != record:
                raise OSError('Profile readback failed')
    finally:
        os.close(fd)


def enroll(root: Path) -> None:
    """Prompt locally. Refuse pipes, redirected transcripts and echo fallback."""
    import getpass
    import sys
    import warnings

    if not sys.stdin.isatty() or not sys.stderr.isatty():
        raise ValueError('A local interactive terminal is required')
    if not (root / 'ZERO/q9boot').is_file() or not (root / 'q9zero.img').is_file():
        raise ValueError('Missing Zero boot files')
    if (root / RELATIVE).exists():
        raise FileExistsError
    print(f'Target: {root / RELATIVE}', file=sys.stderr)
    print('Anyone reading the SD card can use the saved Wi-Fi key.', file=sys.stderr)
    with warnings.catch_warnings():
        warnings.simplefilter('error', getpass.GetPassWarning)
        if getpass.getpass('Type SAVE to confirm or Return to cancel (hidden): ') != 'SAVE':
            print('Cancelled.', file=sys.stderr)
            return
        ssid = getpass.getpass('Network name (hidden): ').encode('utf-8')
        phrase = getpass.getpass('WPA2 passphrase (hidden): ').encode('utf-8')
        if getpass.getpass('Repeat passphrase (hidden): ').encode('utf-8') != phrase:
            raise ValueError('Passphrases differ')
        create(root, ssid, phrase)
    print('SD profile written and verified.', file=sys.stderr)


if __name__ == '__main__':
    import sys
    if len(sys.argv) != 2:
        raise SystemExit('Usage: python3 wifi_profile.py MOUNT_POINT')
    try:
        card = Path(sys.argv[1]).resolve(strict=True)
        if not card.is_mount() or card == Path('/'):
            raise ValueError('Expected a mounted card')
        enroll(card)
    except FileExistsError:
        raise SystemExit('Profile already exists. No replacement performed.') from None
    except (ValueError, OSError, EOFError, Warning, KeyboardInterrupt):
        raise SystemExit('Enrollment stopped. Check the card and terminal before retrying.') from None
