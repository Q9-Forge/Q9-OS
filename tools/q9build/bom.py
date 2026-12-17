"""Resolve ordered boot and disk selections without invoking a cross compiler."""
import json
from pathlib import Path

from .device_descriptor import BOOT_WINDOW_UNITS

ROOT = Path(__file__).resolve().parents[2]
BOM = json.loads((ROOT/'packaging/bom.json').read_text())
TARGETS = BOM['targets']
NETWORK_COMMANDS = BOM['arm64_network_ids']


def expand(target, section, **bindings):
    groups = {**BOM['groups'], **TARGETS[target]}
    values = dict(windows=[f'w{i}' for i in BOOT_WINDOW_UNITS],
                  sata=[f'hd{i}' for i in range(6)], pipe='pipe', term='term',
                  sound='sndpi', extra=[], serial=[])
    values.update(groups.get('defaults', {}))
    values.update(bindings)

    def walk(group, stack):
        if group in stack:
            raise ValueError(f'cyclic BOM reference to {group}')
        for entry in groups[group]:
            if entry.startswith('@'):
                yield from walk(entry[1:], (*stack, group))
            elif entry.startswith('$'):
                value = values[entry[1:]]
                yield from [value] if isinstance(value, str) else value
            else:
                yield entry

    names = list(walk(section, ()))
    if section == 'commands':
        return list(dict.fromkeys(names))
    if len(names) != len(set(names)):
        raise ValueError(f'duplicate module in {target}/{section}')
    return names


def check_boot(target, actual, **bindings):
    expected = expand(target, 'boot', **bindings)
    if actual != expected:
        raise ValueError(f'{target} boot order differs from BOM: {actual} vs {expected}')
