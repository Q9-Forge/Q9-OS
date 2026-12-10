#!/usr/bin/env python3
"""Stage and install the RV64 QEMU disk commands on a host directory."""
from pathlib import Path
import json
import shutil
import sys


def stage(build, names):
    build = Path(build)
    root = build / "rootfs"
    commands = root / "DD/CMDS"
    commands.mkdir(parents=True, exist_ok=True)
    manifest = root / "commands.json"
    if manifest.is_file():
        for stale in set(json.loads(manifest.read_text())) - set(names):
            (commands / stale).unlink(missing_ok=True)
    for name in names:
        shutil.copyfile(build / "modules" / (name + ".mod"), commands / name)
        (commands / name).chmod(0o755)
    manifest.write_text(json.dumps(list(names), indent=2) + "\n")


def install(build, share):
    build, share = Path(build), Path(share)
    commands = json.loads((build / "rootfs/commands.json").read_text())
    target = share / "DD/CMDS"
    target.mkdir(parents=True, exist_ok=True)
    manifest = share / ".q9-commands.json"
    if manifest.is_file():
        for stale in set(json.loads(manifest.read_text())) - set(commands):
            (target / stale).unlink(missing_ok=True)
    for name in commands:
        shutil.copyfile(build / "rootfs/DD/CMDS" / name, target / name)
        (target / name).chmod(0o755)
    manifest.write_text(json.dumps(commands, indent=2) + "\n")


if __name__ == "__main__":
    if len(sys.argv) == 3:
        install(sys.argv[1], sys.argv[2])
    else:
        raise SystemExit("usage: system_image.py BUILD_DIRECTORY SHARE_DIRECTORY")
