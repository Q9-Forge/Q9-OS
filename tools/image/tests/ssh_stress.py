"""Opt-in paired-board test. Use only on an idle development target."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import secrets
import subprocess
import sys
import tempfile
import time
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import q9ssh


def run(args):
    address = q9ssh.discover(args.discover)
    cmd = q9ssh.command(address, args.identity)

    def execute(name):
        result = subprocess.run([*cmd, name], stdin=subprocess.DEVNULL,
                                capture_output=True, timeout=45)
        return result.returncode == 0 and bool(result.stdout)

    with tempfile.TemporaryDirectory() as folder:
        src, dst = Path(folder)/'src', Path(folder)/'dst'
        src.write_bytes(secrets.token_bytes(args.kib*1024))
        for _ in range(args.rounds):
            remote = '/dd/scripts/z'+secrets.token_hex(5)+'.bin'
            if q9ssh.inventory(cmd, remote)[0] != '-'*64:
                raise RuntimeError('Test destination occupied')
            def copy(download):
                start = time.monotonic()
                transfer = q9ssh.command(address, args.identity, dst if download else src, remote, download)
                if args.block:
                    index = next(i for i, v in enumerate(transfer) if v.startswith('buffer='))
                    transfer[index] = 'buffer='+str(args.block)
                result = subprocess.run(transfer, stdin=subprocess.DEVNULL, capture_output=True, timeout=150)
                if result.returncode:
                    raise RuntimeError('Download failed' if download else 'Upload failed')
                print('download' if download else 'upload', round(args.kib/(time.monotonic()-start), 1), 'KiB/s')
            copy(False)
            try:
                copy(True)
                if src.read_bytes() != dst.read_bytes():
                    raise RuntimeError('Content mismatch')
                dst.unlink()
            finally:
                deleted = subprocess.run([*cmd, 'del '+remote], stdin=subprocess.DEVNULL,
                                         capture_output=True, timeout=45)
                if deleted.returncode or q9ssh.inventory(cmd, remote)[0] != '-'*64:
                    raise RuntimeError('Check disposable file '+remote)
            print('Verified bytes and cleanup')
    with ThreadPoolExecutor(max_workers=2) as pool:
        for i in range(args.pairs):
            if not all(list(pool.map(execute, ('mdir','mfree')))):
                raise RuntimeError('Concurrent exec failed')
            print('Session pair', i+1, 'passed')
    if not execute('ping'):
        raise RuntimeError('Gateway ping failed')
    print('Gateway ping passed')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--discover', required=True)
    parser.add_argument('--identity', type=Path, default=Path.home()/'.ssh/q9-zero')
    parser.add_argument('--block', type=int, choices=[4096,8192,16384,32768])
    parser.add_argument('--kib', type=int, default=256)
    parser.add_argument('--rounds', type=int, default=2)
    parser.add_argument('--pairs', type=int, default=4)
    try:
        run(parser.parse_args())
    except subprocess.SubprocessError:
        sys.exit('SSH operation timed out')
    except (ValueError, RuntimeError, OSError) as exc:
        sys.exit(str(exc))
