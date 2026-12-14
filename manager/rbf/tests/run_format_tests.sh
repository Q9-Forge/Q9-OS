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
"$cc" -std=c11 -Wall -Wextra -Werror -I"$root/include" -I"$root/kernel/paramblock" \
    "$here/manager_read_test.c" "$here/../common/rbf_format.c" -o "$tmp/manager-test"
"$tmp/manager-test" "$tmp/os9000.img" os9000
"$tmp/manager-test" "$tmp/classic.img" classic

"$cc" -std=c11 -Wall -Wextra -Werror -I"$root/include" -I"$root/kernel/paramblock" \
    "$here/manager_write_test.c" "$here/../common/rbf_format.c" -o "$tmp/write-test"
"$tmp/write-test" "$tmp/os9000.img"

"$cc" -std=c11 -Wall -Wextra -Werror -I"$root/include" -I"$root/kernel/paramblock" \
    "$here/manager_fs_test.c" "$here/../common/rbf_format.c" -o "$tmp/fs-test"
"$tool" create "$tmp/fs.img" --size 8M --format os9000-x86 --tree "$tmp/tree"
"$tmp/fs-test" "$tmp/fs.img"
"$cc" -std=c11 -Wall -Wextra -Werror -I"$root/include" -I"$root/kernel/paramblock" \
    "$here/manager_image_test.c" "$here/../common/rbf_format.c" -o "$tmp/image-test"
if [ "$#" -ne 0 ]; then
    [ "$#" -eq 4 ] || { echo "usage: $0 [image byte-offset /dd/path reference]" >&2; exit 2; }
    "$tmp/image-test" "$@"
fi
python3 "$here/os9000_images.py" "$tmp"
"$tmp/fs-test" "$tmp/big-endian.img" be
# allocation bitmap against the blocks the tree uses (rbf check, Q9-Tools after PR #38)
if "$tool" check -? >/dev/null 2>&1; then
    "$tool" check "$tmp/fs.img"
else
    echo "rbf check: skipped, $tool has no check command"
fi
# the independent host reader must see what the manager wrote
"$tool" extract "$tmp/fs.img" "$tmp/fs-out"
python3 - "$tmp/fs-out" <<'PY'
import pathlib, sys
out = pathlib.Path(sys.argv[1])
big = bytes((i * 7 + 3) & 0xff for i in range(5000))
assert (out / 'keep_big.dat').read_bytes() == big
assert (out / 'keepdir' / 'keep_small.txt').read_bytes() == b'abcdefghij'
assert not (out / 'big.dat').exists() and not (out / 'newdir').exists()
assert (out / 'sub' / 'test.txt').read_bytes() == b'Hallo OS9000\n'
assert (out / 'keep_frag.dat').read_bytes() == bytes((i * 13 + 5) & 0xff for i in range(80 * 512))
print('OS-9000 image after manager writes, independent reader: OK')
PY


# classic volumes written by the manager, cluster size 1, 2 and 3 (sparse 300 and 600 MiB images)
"$cc" -std=c11 -Wall -Wextra -Werror -I"$root/include" -I"$root/kernel/paramblock" \
    "$here/manager_classic_test.c" "$here/../common/rbf_format.c" -o "$tmp/classic-test"
for size in 2M 300M 600M; do
    "$tool" create "$tmp/c$size.img" --size "$size" --sector-size 512 --format os9-68k --tree "$tmp/tree"
    "$tmp/classic-test" "$tmp/c$size.img"
    "$tool" extract "$tmp/c$size.img" "$tmp/c$size-out"
    python3 - "$tmp/c$size-out" <<'PY'
import pathlib, sys
out = pathlib.Path(sys.argv[1])
assert (out / 'keep_c.dat').read_bytes() == bytes((i * 7 + 11) & 0xff for i in range(5000))
assert (out / 'keepdir' / 'keep_small').read_bytes() == bytes((i * 7 + 11) & 0xff for i in range(10))
assert (out / 'sub' / 'test.txt').read_bytes() == b'Hallo OS9000\n'
assert not (out / 'grow.dat').exists() and not (out / 'cdir').exists()
PY
    if "$tool" check -? >/dev/null 2>&1; then "$tool" check "$tmp/c$size.img"; fi
done
echo "classic images after manager writes, independent reader: OK"
