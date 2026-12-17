#!/usr/bin/env python3
"""Synchronize a distribution with a running Q9 shell."""
import argparse
from pathlib import Path
import sys


def main():
    image = Path(__file__).resolve().parent
    ports = image.parents[1]/'kernel/ports'
    sys.path[:0] = [str(image/'x86'), str(ports/'arm32'), str(ports/'esp32'), str(ports/'arm64/pi400/native')]
    import deploy_zero
    import sync_dd
    import sync_esp32
    import install_tool

    parser = argparse.ArgumentParser(description=__doc__)
    targets = parser.add_subparsers(dest='target', required=True)
    for name, adapter in [('zero', deploy_zero), ('pc', sync_dd), ('esp32', sync_esp32), ('pi400', install_tool)]:
        sub = targets.add_parser(name, help=adapter.__doc__)
        adapter.configure(sub)
        sub.set_defaults(run=adapter.run)
    args = parser.parse_args()
    args.run(args)


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, RuntimeError) as exc:
        sys.exit(f'ddsync failed: {exc}')
