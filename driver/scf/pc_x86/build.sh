#!/bin/sh
set -eu
here=$(cd "$(dirname "$0")" && pwd)
exec sh "$here/../../../tools/image/x86/build_module.sh" "$here" scpc "$@"
