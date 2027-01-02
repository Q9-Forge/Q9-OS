"""Login programs of the 64-bit systems: sources and compiler options."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
RUNTIME = ROOT/'lib/q9rt'
LOGIN = ['cmds/login/native/login.c', 'lib/q9rt/q9param.c']
PROGRAMS = {
    'login': (LOGIN, []),
    'su': (LOGIN, ['-DQ9_SU']),
    'passwd': (['cmds/passwd/passwd.c'], []),
    # tsmon is shared with the 32-bit systems and starts at q9_main.
    'tsmon': (['cmds/tsmon/tsmon.c', 'lib/q9rt/native/net/program_native.c'], []),
}


def sources(name):
    """Sources of one program with the runtime it is linked to."""
    return [*(ROOT/part for part in PROGRAMS[name][0]), RUNTIME/'native_entry.c',
            RUNTIME/'q9rt_native.c', ROOT/'kernel/core/q9k_string.c']


def options(name, platform):
    """Compiler options. The platform name appears in the tsmon prompt."""
    return [*PROGRAMS[name][1], '-DQ9_PLAIN_ARGUMENTS', f'-DQ9_PLATFORM_NAME="{platform}"',
            '-I'+str(ROOT/'lib/account'), '-I'+str(RUNTIME), '-I'+str(ROOT/'include'),
            '-I'+str(ROOT/'kernel/core'), '-ffunction-sections', '-fdata-sections']
