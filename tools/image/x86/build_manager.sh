#!/bin/sh
# Package a parameter-block file manager with the common x86 module builder.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../.." && pwd)
manager=$1
name=$manager
module=
stack=4096
set --
case "$manager" in
    scf) set -- -DFM_KCALL=q9scfx_kcall -DFM_DRIVER_INIT=q9scfx_drv_initcall ;;
    rbf) name=rbf32; module=rbf; stack=8192   # file rbf32, module rbf; Q$Time for OS-9000 time stamps
         set -- -DFM_KCALL=q9rbfx_kcall -DFM_DRIVER_INIT=q9rbfx_drv_initcall
         export Q9X_EXTRA_SOURCES=manager/rbf/common/rbf_format.c ;;
    pipe) name=pipeman; set -- -DFM_KCALL=q9pipex_kcall
          export Q9X_EXTRA_SOURCES=manager/pipe/pipe_common/pipe.c ;;
    *) echo "Unknown file manager $manager" >&2; exit 1 ;;
esac
module=${module:-$name}
src="$repo/manager/$manager/${manager}_common"
upper=$(printf '%s' "$manager" | tr '[:lower:]' '[:upper:]')
export Q9X_MODULE_ENTRY="$here/fm_entry.S" Q9X_MODULE="$module"
exec sh "$here/build_dispatch.sh" "$src" "$name" "$src/q9$manager.c" \
    -DFM_HEADER=\"q9$manager.h\" -DFM_STATE=Q9${upper}X_STATE_SIZE \
    -DFM_STACK="$stack" -DFM_DISPATCH=q9${manager}x_dispatch "$@"
