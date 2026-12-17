"""Validate local checkouts for optional Q9 network builds. Never fetch."""
from pathlib import Path
import subprocess

PINS = {
    'wolfssl': '3c5eead44904df64e6a5a1f4ebdce377d35a849a',
    'wolfssh': '8221e4ee48c93da6cea3325a91de2ecc00ae5f56',
}


def checkout(path, name='wolfssl'):
    directory = Path(path).resolve()
    if subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=directory,
                               text=True).strip() != PINS[name]:
        raise SystemExit(f'unexpected {name} revision')
    subprocess.run(['git', 'diff', '--quiet', 'HEAD'], cwd=directory, check=True)
    return directory


def wpa_sources(path):
    base = checkout(path) / 'wolfcrypt/src'
    return [base / (name + '.c') for name in ('sha', 'hmac', 'aes', 'pwdbased', 'hash', 'wc_port')]
