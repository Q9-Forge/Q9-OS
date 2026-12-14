"""Embed the distribution's WinMan diagnostics for use before SD is mounted."""
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'tools/image/common'))
from procedures import window_package

_, scripts = window_package(Path(sys.argv[1]), ())
with Path(sys.argv[2]).open('w') as out:
    for name, records in scripts.items():
        # wdev needs processes. wwild needs the full device/path lifetime.
        if not name.startswith('w') or name in ('wdev', 'wwild'):
            continue
        lines = records.decode('ascii').splitlines()
        for line in lines:
            if len(line) >= 128 or not line.startswith(('echo ', 'window ', 'display ', 'iniz -k ')):
                raise ValueError(f'unsupported monitor record in {name}: {line}')
        # WinMan supplies resident windows to this monitor and the host tests.
        lines = [line for line in lines if not line.startswith('iniz -k ')]
        script = '\r'.join(lines) + '\r'
        out.write('{' + json.dumps(name) + ', ' + json.dumps(script) + '},\n')
