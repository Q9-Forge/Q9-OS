"""Compile the account test and compare its hash with hashlib."""
from pathlib import Path
import hashlib
import os
import subprocess
import tempfile

here = Path(__file__).resolve().parent
with tempfile.TemporaryDirectory() as folder:
    program = Path(folder)/'account_test'
    subprocess.run([os.environ.get('CC', 'cc'), '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-I'+str(here.parents[2]/'include'),
                    here/'account_test.c', '-o', program], check=True)
    _, mark, rounds, salt, value = subprocess.check_output([program], text=True).strip().split('$')
assert mark == 'q9p'
expected = hashlib.pbkdf2_hmac('sha256', 'Grüße 2027'.encode(), bytes.fromhex(salt), int(rounds))
assert bytes.fromhex(value) == expected
print('PASS account file and password hash,', rounds, 'rounds')
