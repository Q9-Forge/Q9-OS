"""Compatibility entry for native module builders."""
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from kernel_common.device_descriptor import build_block_descriptor, build_descriptor, build_remote_descriptor, build_pipe_descriptor, build_sound_descriptor
