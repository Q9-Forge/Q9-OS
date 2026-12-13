#!/usr/bin/env python3
"""OS-9 sleep unit conversion, rounding and overflow boundaries."""
from pathlib import Path
import os
import subprocess
import sys
root = Path(__file__).resolve().parents[1]
out = root/'build/sleep-test'; out.mkdir(parents=True, exist_ok=True)
cc = os.environ.get('Q9A_HOST_CC') or (subprocess.check_output(['xcrun', '--find', 'clang'], text=True).strip() if sys.platform == 'darwin' else 'cc')
source = out/'check.c'
source.write_text(r'''
#include "sleep.h"
int main(void) {
    if (q9a_sleep_delay(0, 100) != UINT64_MAX ||
        q9a_sleep_delay(0x80000000U, 100) != UINT64_MAX) return 1;
    if (q9a_sleep_delay(1, 100) != 0 || q9a_sleep_delay(2, 100) != 1 ||
        q9a_sleep_delay(4, 100) != 3) return 2;
    if (q9a_sleep_delay(0x80000001U, 100) != 0 ||
        q9a_sleep_delay(0x80000003U, 100) != 0 ||
        q9a_sleep_delay(0x80000040U, 100) != 24 ||
        q9a_sleep_delay(0x80000100U, 100) != 99 ||
        q9a_sleep_delay(0x80000100U, 60) != 59) return 3;
    if (q9a_sleep_delay(0x7fffffffU, 100) != 2147483646ULL ||
        q9a_sleep_delay(0xffffffffU, 100) != 838860798ULL ||
        q9a_sleep_delay(0xffffffffU, UINT32_MAX) != 4294967294ULL) return 4;
    return 0;
}
''')
subprocess.run([cc, '-std=c11', '-Wall', '-Wextra', '-Werror', '-I', str(root),'-I'+str(root.parents[1]/'native'),'-I'+str(root.parents[1]/'core'), str(source), '-o', str(out/'check')], check=True)
subprocess.run([str(out/'check')], check=True)
print('PASS OS-9 sleep: indefinite, yield, n-1 ticks, fractional units and saturation')
