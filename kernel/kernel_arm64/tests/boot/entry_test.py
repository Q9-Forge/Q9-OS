#!/usr/bin/env python3
"""Build the shared test kernel and exercise its entry on virt and raspi4b."""
from pathlib import Path
import os
import subprocess
import sys
here=Path(__file__).resolve().parents[2]
build=Path(sys.argv[1]).resolve()/'entry-test'
env={**os.environ,'Q9A_BOARD':'virt','Q9A_VARIANT':'test','Q9A_BOOT_SOURCE':'memory',
     'Q9A_INIT_CONFIG':str(here/'init/default.json'),
     'Q9A_TERM_CONFIG':str(here.parents[1]/'driver/scf/scpl011/desc/term.json'),
     'Q9A_DD_CONFIG':str(here.parents[1]/'driver/remote/dwio/desc/dd.json')}
subprocess.run(['sh',str(here/'build.sh'),str(build)],env=env,check=True)
subprocess.run([sys.executable,str(here/'tests/boot/relocation_test.py'),str(build)],check=True)
