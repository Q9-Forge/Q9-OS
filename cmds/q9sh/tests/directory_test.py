#!/usr/bin/env python3
"""Build and run the q9sh directory test on the host."""
import pathlib, subprocess, sys, tempfile

here = pathlib.Path(__file__).resolve().parent
with tempfile.TemporaryDirectory() as work:
    program = pathlib.Path(work) / 'directory_test'
    subprocess.run(['cc', '-std=gnu11', '-O1', '-Wall', '-Wno-unused-function', '-fsanitize=address,undefined',
                    f'-I{here.parents[2] / "include"}', '-DQ9SH_Q9_RUNTIME', '-DQ9SH_NO_NATIVE_MAIN', '-DQ9SH_PLATFORM_NAME="test"',
                    '-Dq9_open=test_open', '-Dq9_read=test_read', '-Dq9_close=test_close',
                    '-Wl,-undefined,dynamic_lookup' if sys.platform == 'darwin'
                    else '-Wl,--unresolved-symbols=ignore-all',
                    str(here / 'directory_test.c'), '-o', str(program)], check=True)
    subprocess.run([program], check=True)
