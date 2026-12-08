#!/usr/bin/env python3
"""Build the Q9 ESP32 kernel, resident modules, and complete flash image."""
import subprocess
import sys
from pathlib import Path

here = Path(__file__).resolve().parent
for script in ('build.py', 'modules.py', 'pack.py'):
    subprocess.run([sys.executable, str(here / script)], check=True)
print(f"Flash image: {here / 'build/q9esp32-flash.bin'}")
