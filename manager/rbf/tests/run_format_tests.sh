#!/bin/sh
# Host-side decoding and manager tests against freshly generated disk images.
set -eu
here=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
root=$(CDPATH= cd -- "$here/../../.." && pwd)
tool=${RBF_TOOL:-"$root/../Q9-Tools/DEVELOPMENT/rbf/rbf"}
cc=${CC:-cc}
[ -x "$tool" ] || { echo "Set RBF_TOOL to the host rbf utility" >&2; exit 1; }
tmp=$(mktemp -d "${TMPDIR:-/tmp}/q9-rbf-test.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
mkdir -p "$tmp/tree/sub"
printf 'Hallo OS9000\n' > "$tmp/tree/sub/test.txt"
python3 -c 'import pathlib,sys; pathlib.Path(sys.argv[1]).write_bytes(bytes(range(256))*4)' "$tmp/tree/sub/large"
"$tool" create "$tmp/os9000.img" --size 8M --format os9000-x86 --tree "$tmp/tree"
"$tool" create "$tmp/classic.img" --size 2M --sector-size 512 --format os9-68k --tree "$tmp/tree"
"$cc" -std=c11 -Wall -Wextra -Werror "$here/../common/rbf_format.c" "$here/format_test.c" -o "$tmp/format-test"
"$tmp/format-test"
"$cc" -std=c11 -Wall -Wextra -Werror -I"$root/include" -I"$root/kernel/kernel_x86" -I"$root/kernel/kernel_common" \
    "$here/manager_read_test.c" "$here/../common/rbf_format.c" -o "$tmp/manager-test"
"$tmp/manager-test" "$tmp/os9000.img" os9000
"$tmp/manager-test" "$tmp/classic.img" classic

"$cc" -std=c11 -Wall -Wextra -Werror -I"$root/include" -I"$root/kernel/kernel_x86" -I"$root/kernel/kernel_common" \
    "$here/manager_write_test.c" "$here/../common/rbf_format.c" -o "$tmp/write-test"
"$tmp/write-test" "$tmp/os9000.img"
