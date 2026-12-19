#!/bin/sh
set -eu
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../.." && pwd)
out=$1
modfix=$out/kernel/q9x86_modfix
tools=${Q9_TOOLS_ROOT:-"$repo/../Q9-Tools"}
net=manager/network/common
Q9X_PIC_ENTRY="$here/direct_driver.S" Q9X_EXTRA_SOURCES=kernel/core/q9k_string.c \
    sh "$here/build_module.sh" "$repo/driver/network/e1000" e1000 "$out/e1000" "$modfix" -Os -I"$tools/ports/common/include"
Q9X_PIC_ENTRY="$here/netip.S" Q9X_MODULE_SOURCE="$repo/$net/module.c" \
    Q9X_EXTRA_SOURCES="$net/service.c $net/tcp.c $net/dns.c $net/route.c kernel/core/q9k_string.c $tools/ports/common/paramblock/arithmetic.c" \
    sh "$here/build_module.sh" "$repo/$net" netip "$out/netip" "$modfix" -Os -I"$tools/ports/common/include"
Q9X_MODULE_ENTRY="$here/fm_entry.S" Q9X_EXTRA_SOURCES="kernel/ports/x86/port/sock_request.c kernel/core/q9k_string.c" \
    sh "$here/build_module.sh" "$repo/manager/network/paramblock" sockman "$out/sockman" "$modfix" \
    '-DFM_HEADER="q9k_osglob.h"' -DFM_STATE=128 -DFM_STACK=8192 -DFM_DISPATCH=sock_dispatch \
    -DFM_KCALL=sock_kcall -Os -I"$tools/ports/common/include"
python3 - "$here" "$out" <<'PY'
from pathlib import Path
import sys
sys.path.insert(0, sys.argv[1])
from private_program import root, tools, build
out=Path(sys.argv[2])
bsd=root/'lib/q9rt/paramblock'
sys.path.insert(0,str(root/'tools'))
from q9build.bom import expand
build('netstart',[root/'manager/network/paramblock/netstart.c'],out,out/'cmds',direct=True)
for name in expand('x86','pc_clients'):
    if name=='ping':
        sources=[root/'manager/network/paramblock/ping.c',bsd/'resolver.c']
    elif name=='wget':
        sources=[root/'manager/network/paramblock/wget.c',bsd/'sockets.c',bsd/'resolver.c']
    else:
        sources=[tools.parent/'NETWORK'/name/(name+'.c'),bsd/'net_tools.c',bsd/'sockets.c',bsd/'resolver.c']
    build(name,sources,out,out/'cmds',['-I'+str(bsd/'SPF/BSD')],direct=name in ('ping','wget'))
PY
