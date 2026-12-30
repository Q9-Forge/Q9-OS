"""TCP and UDP programs of the 64-bit systems: sources and compiler options."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
NATIVE = ROOT/'lib/q9rt/native/net'
BSD = ROOT/'lib/q9rt/paramblock'
STACK = 32768

# Programs with main(), from Q9-Tools. Some have a source of their own for
# the native systems, next to the one for the serial generations.
TOOLS = {name: f'NETWORK/{name}/{name}.c' for name in
         ('host', 'ifconfig', 'proto', 'service', 'tcprecv', 'tcpsend')}
TOOLS |= {name: f'NETWORK/{name}/{name}_native.c' for name in ('telnet', 'tftp')}
TOOLS['q9ai'] = 'AI/q9ai/q9ai.c'
# Programs with q9_main(), shared with the parameter-block targets.
CLIENTS = {name: f'manager/network/paramblock/{name}.c' for name in ('sntp', 'wget')}
# Further sources and options of single programs. q9ai.c is also built by the
# K&R compiler of the 68k system.
PARTS = {'q9ai': ['AI/q9ai/q9ai_native.c']}
OPTIONS = {'q9ai': ['-std=gnu11', '-Wno-implicit-int', '-Wno-return-type', '-Wno-strict-prototypes',
                    '-Wno-deprecated-non-prototype', '-Wno-unused-parameter']}
PROGRAMS = (*TOOLS, *CLIENTS)


def options(tools):
    """Include paths ahead of those of the port, and definitions."""
    return ['-D__Q9_NATIVE64__=1', '-DQ9_RESOLVER_TRANSPORT=q9_native_resolve',
            '-fno-strict-aliasing', '-Wno-pointer-sign', '-Wno-sign-compare',
            *('-I'+str(p) for p in (tools/'ports/common/include', ROOT/'lib/q9rt/native',
                                    BSD, BSD/'SPF/BSD'))]


def library(tools):
    """Sources linked into every program, besides the q9rt service wrappers."""
    return [BSD/'sockets.c', BSD/'resolver.c', BSD/'net_tools.c', NATIVE/'bsd_native.c',
            tools/'ports/common/native_runtime.c']


def sources(name, tools):
    """Sources of one program and whether it uses the q9_main entry."""
    if name in TOOLS:
        return [*(tools/part for part in (TOOLS[name], *PARTS.get(name, []))),
                tools/'ports/common/native_start.c'], False
    return [ROOT/CLIENTS[name], NATIVE/'program_native.c'], True
