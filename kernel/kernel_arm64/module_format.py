"""Compatibility import for existing native module build tools."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from kernel_common.module_format import (CRC_RESIDUE, FORMAT_REVISION, HEADER_SIZE,
                                         MODULE_SYNC, RISCV_MODULE_SYNC, crc24, seal)
