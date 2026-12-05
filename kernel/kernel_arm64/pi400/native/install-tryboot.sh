#!/bin/sh
# Run on the Pi as root, alongside q9pi400.img and tryboot.txt.
set -eu
cd "$(dirname "$0")"
test "$(id -u)" = 0 || { echo 'Run this script with sudo.' >&2; exit 1; }
case "$(tr -d '\000' < /proc/device-tree/model)" in
    *'Raspberry Pi 400'*) ;;
    *) echo 'This image is for the Raspberry Pi 400.' >&2; exit 1 ;;
esac
boot=/boot/firmware
test -f "$boot/config.txt" || boot=/boot
test -f "$boot/config.txt"
test -f q9pi400.img
test -f tryboot.txt
if test -f "$boot/autoboot.txt" && grep -Eq '^[[:space:]]*tryboot_a_b[[:space:]]*=[[:space:]]*1' "$boot/autoboot.txt"; then
    echo 'Existing A/B tryboot configuration needs review before deployment.' >&2
    exit 1
fi
backup=$(mktemp -d "$boot/q9-backup-XXXXXXXX")
for name in tryboot.txt q9pi400.img; do
    if test -f "$boot/$name"; then cp "$boot/$name" "$backup/$name"; fi
done
cp q9pi400.img "$boot/q9pi400.img"
cp tryboot.txt "$boot/tryboot.txt"
cmp q9pi400.img "$boot/q9pi400.img"
cmp tryboot.txt "$boot/tryboot.txt"
sync
echo "Saved previous trial files in $backup. Starting a one-time native Q9 boot."
echo 'Watch HDMI for the Q9 shell. Run update to receive the next image over USB.'
echo 'Power-cycle the Pi to return to its normal boot configuration if input is unavailable.'
reboot '0 tryboot'
