#!/usr/bin/env python3
"""Run the CPU-neutral PIPEMAN core with memory and undefined-behavior checks."""
from pathlib import Path
import os,subprocess,tempfile
here=Path(__file__).resolve().parent
with tempfile.TemporaryDirectory(prefix='q9-pipe-core-') as tmp:
    binary=Path(tmp)/'test'
    subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-O2','-fsanitize=address,undefined',
        str(here/'pipe_common_test.c'),str(here.parent/'pipe_common/pipe.c'),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
print('CPU-neutral PIPEMAN FIFO, backpressure, named lifetime, cancellation, notification and exact allocation cleanup passed (ASan/UBSan).')
