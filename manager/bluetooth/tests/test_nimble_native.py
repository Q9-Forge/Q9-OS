"""Run the upstream NimBLE host against the Q9 simulated HCI controller."""
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
from nimble_native_sources import FLAGS, includes, sources

nimble = Path(sys.argv[1]).resolve()
with TemporaryDirectory(prefix='q9-nimble-native-') as folder:
    executable = Path(folder) / 'test'
    discard_unused = '-Wl,-dead_strip' if sys.platform == 'darwin' else '-Wl,--gc-sections'
    subprocess.run([os.getenv('Q9A_HOST_CC', 'cc'), '-std=gnu11', '-O1', '-g', '-ffunction-sections',
                    '-fdata-sections', discard_unused, *FLAGS, *includes(nimble),
                    *sources(nimble), '-o', executable], check=True)
    subprocess.run([executable], check=True)
