"""Compatibility entry for native module builders."""
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from kernel_common.init_module import build_init
