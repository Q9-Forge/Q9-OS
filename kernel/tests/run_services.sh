#!/bin/sh
set -eu
cd "$(dirname "$0")/../core"
out=$(mktemp -d)
trap 'rm -f "$out/services"; rmdir "$out"' EXIT
"${CC:-cc}" -std=c11 -O2 -Wall -Wextra -Werror -DQ9X_HOSTED -I. -I../../include \
    -fsanitize=address,undefined ../tests/services_test.c q9k_services.c \
    q9k_arena.c q9k_moddir.c q9k_module.c -o "$out/services"
"$out/services"
echo "PASS shared kernel services"
