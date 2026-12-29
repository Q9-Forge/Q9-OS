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


def ssh_sources(ssl, ssh):
    crypto = checkout(ssl) / 'wolfcrypt/src'
    server = checkout(ssh, 'wolfssh') / 'src'
    return [directory / (name + '.c') for directory, names in (
        (server, 'ssh internal io port log ossh'),
        (crypto, 'aes asn ecc hash hmac memory coding signature random sha256 sha512 sp_int wc_port wolfmath wc_encrypt error '
                 'ed25519 fe_low_mem ge_low_mem fe_operations ge_operations'),
    ) for name in names.split()]


def ssh_program_sources(root, ssl, ssh):
    src = root / 'manager/network/ssh'
    return [*ssh_sources(ssl, ssh), src/'session.c', root/'lib/terminal/vt.c',
            src/'client.c', src/'q9ssh.c']
