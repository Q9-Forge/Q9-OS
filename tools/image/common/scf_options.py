"""Emit the standard SCF path and unit records for assembler descriptors."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from q9build.device_descriptor import scf_options

if __name__ == '__main__':
    path, unit = scf_options({'path_options': 'console'})
    data = path + unit
    Path(sys.argv[1]).write_text(''.join(
        '.byte ' + ','.join(map(str, data[i:i+16])) + '\n'
        for i in range(0, len(data), 16)))
