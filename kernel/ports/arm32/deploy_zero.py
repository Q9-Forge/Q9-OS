"""Build selected Pi Zero components and sync over pinned SSH."""
import os
from pathlib import Path
import subprocess
import tempfile

from network_files import commands, modules

ssh_components = ('q9ssh', 'rng', 'bcmrng')


def configure(parser):
    parser.add_argument('--discover', required=True, metavar='INTERFACE')
    parser.add_argument('--identity', type=Path, default=Path.home()/'.ssh/q9-zero')
    parser.add_argument('--reboot', action='store_true', help='Restart if a resident component changes')
    parser.add_argument('--dry-run', action='store_true', help='Build and compare only')
    parser.add_argument('components', nargs='+', choices=commands + modules + ssh_components)


def run(args):
    import q9ssh
    if 'wget' in args.components and not os.environ.get('Q9_TLS_ROOTS'):
        raise ValueError('Set Q9_TLS_ROOTS to build the HTTPS client')
    if len(set(args.components)) != len(args.components):
        raise ValueError('Duplicate component')
    if not args.identity.is_file() or not Path(str(args.identity)+'.known_hosts').is_file():
        raise ValueError('Both an identity and its .known_hosts pin are required')
    build = Path(__file__).resolve().with_name('build.sh')
    with tempfile.TemporaryDirectory() as folder:
        env = dict(os.environ, Q9_ARM32_OUT=folder)
        try:
            groups = {'ssh' if name in ssh_components else 'network' for name in args.components}
            for group in sorted(groups):
                subprocess.run(['sh', build, group], env=env, check=True)
            pairs = [(Path(folder)/(name+'.mod'), name) for name in args.components]
            address = q9ssh.discover(args.discover)
            if q9ssh.synchronize(address, args.identity, pairs, args.reboot, args.discover, args.dry_run):
                raise RuntimeError('Unable to request restart')
        except subprocess.SubprocessError:
            raise RuntimeError('Build or verification failed') from None
