#!/usr/bin/env python3
"""Stage and install the RV64 QEMU disk commands on a host directory."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]/'tools/image/common'))
import rootfs


stage = rootfs.stage


def install(build, share):
    rootfs.install(build, share, track_commands=True)


if __name__ == "__main__":
    if len(sys.argv) == 3:
        install(sys.argv[1], sys.argv[2])
    else:
        raise SystemExit("usage: system_image.py BUILD_DIRECTORY SHARE_DIRECTORY")
