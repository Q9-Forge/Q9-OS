#!/usr/bin/env bash
# Install the pinned Linux tools published in Espressif's IDF v5.4.3 tool catalog.
set -euo pipefail
dest=${1:?Specify a tool directory}
mkdir -p "$dest"

unpack() {
    local url=$1 checksum=$2 archive
    archive="$dest/${url##*/}"
    curl --fail --silent --show-error --location --retry 3 "$url" --output "$archive"
    printf '%s  %s\n' "$checksum" "$archive" | sha256sum --check
    tar -xJf "$archive" -C "$dest"
}

unpack 'https://github.com/espressif/crosstool-NG/releases/download/esp-14.2.0_20250730/xtensa-esp-elf-14.2.0_20250730-x86_64-linux-gnu.tar.xz' \
    '4fd6d2517f55161056b735cc53c7ccfa59c30a574a0f4decfad77cae4ca5f711'
unpack 'https://github.com/espressif/qemu/releases/download/esp-develop-9.2.2-20250817/qemu-xtensa-softmmu-esp_develop_9.2.2_20250817-x86_64-linux-gnu.tar.xz' \
    '588bfaccd0f929650655d10a580f020c6ba9c131712d8fa519280081b8d126eb'

python3 -m venv "$dest/python"
"$dest/python/bin/python" -m pip install 'esptool==4.8.1'
"$dest/xtensa-esp-elf/bin/xtensa-esp32-elf-gcc" --version
"$dest/qemu/bin/qemu-system-xtensa" --version
{
    echo "Q9E_CC=$dest/xtensa-esp-elf/bin/xtensa-esp32-elf-gcc"
    echo "Q9E_QEMU=$dest/qemu/bin/qemu-system-xtensa"
    echo "Q9E_PYTHON=$dest/python/bin/python"
} >> "${GITHUB_ENV:?}"
