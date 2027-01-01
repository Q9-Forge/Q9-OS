#!/bin/sh
# Bare-metal ARM1176 build of the common parameter-block kernel.
set -eu
cd "$(dirname "$0")"
prefix=${CROSS_COMPILE:-arm-none-eabi-}
out=${Q9_ARM32_OUT:-build}
mkdir -p "$out"
sync=$(PYTHONPATH=../../../tools python3 -c 'from q9build.module_format import ARM32_MODULE_SYNC; print(ARM32_MODULE_SYNC)')
video=../../../driver/video
tools=${Q9_TOOLS_ROOT:-../../../../Q9-Tools}
if [ "${Q9_RAM_SOCKETS:-0}" = 1 ] && [ "${Q9_NETCHECK_SERIAL:-0}" != 1 ]; then
    echo "Socket RAM demo needs Q9_NETCHECK_SERIAL=1" >&2
    exit 1
fi
build_module() {
    name=$1 kind=$2
    shift 2
    "${prefix}gcc" -mcpu=arm1176jzf-s -marm -mfloat-abi=soft -mno-unaligned-access \
        -ffreestanding -nostdlib -fpic -msingle-pic-base -mpic-register=r9 \
        -mno-pic-data-is-text-relative -fno-jump-tables -Os -Wall -Wextra -Werror \
        -Wl,--emit-relocs -T module.ld -I../../../include "$@" -lgcc -o "$out/$name.elf"
    python3 pack_module.py "$out/$name.elf" "$out/$name.mod" "$kind"
}
rt=../../../lib/q9rt
program() {
    mod=$1; shift
    build_module "$mod" 0x101 -DQ9_STATE=16384 -Wl,--defsym=state_size=16384 -I"$rt" -I../../paramblock -I../../core -fno-builtin -DQ9X_MODULE_SYNC="$sync" program_entry.S "$rt/q9rt.c" "$@"
}
if [ "${1:-}" = bluetooth-worker ]; then
    program btserve ../../../cmds/btserve/btserve.c
    exit 0
fi
config() {
    name=$1; shift
    "${prefix}gcc" -c -mcpu=arm1176jzf-s -marm -I"$out" -DQ9X_MODULE_SYNC="$sync" "$@" -o "$out/$name.o"
    "${prefix}objcopy" -O binary -j .text "$out/$name.o" "$out/$name.mod"
    PYTHONPATH=../../../tools python3 - "$out/$name.mod" <<'PY'
import sys
from pathlib import Path
from q9build.module_format import seal
p=Path(sys.argv[1])
m=bytearray(p.read_bytes())
m+=bytes(-len(m)%4+4)
p.write_bytes(seal(m))
PY
}
resident() {
    mod=$1 kind=$2 start=$3; shift 3
    build_module "$mod" "$kind" -DQ9_START="$start" -DQ9_STATE=1024 -Wl,--defsym=state_size=1024 -I. -I../../paramblock -I../../core -DQ9X_MODULE_SYNC="$sync" -fno-builtin system_entry.S "$@"
}
if [ "${1:-}" = ssh ]; then
    common=../../../tools/image/common
    python3 "$common/scf_options.py" "$out/scf_options.inc"
    config rng "$common/desc_term.S" -DQ9_TERM_PORT=0x20104000 '-DQ9_TERM_NAME="rng"' '-DQ9_TERM_DRIVER="bcmrng"'
    resident bcmrng 0xe01 rng_driver -DQ9_RNG_BASE=0x20104000 ../../../driver/scf/bcmrng/bcmrng.c
    python3 build_ssh.py --out "$out" --tools "$tools" --wolfssl "${Q9_WOLFSSL:?}" --wolfssh "${Q9_WOLFSSH:?}"
    exit 0
fi
config sock ../../../tools/image/common/desc_sock.S
resident sockman 0xd01 start_manager -DQ9_SOCKMAN manager_entry.c ../../../manager/network/paramblock/sockman.c ../../core/q9k_string.c
build_module wifipi 0x0e01 -Iinclude driver_entry.S ../../../driver/network/pi_zero/wifi.c \
    ../../../driver/sdio/common/discover.c ../../../driver/network/brcm/chip.c ../../../driver/network/brcm/firmware.c ../../../driver/network/brcm/scan.c ../../core/q9k_string.c
net=../../../manager/network/common
build_module netip 0x0c01 -DQ9_START=netip_entry -I../../core -fno-builtin system_entry.S \
    "$net/module.c" "$net/service.c" "$net/tcp.c" "$net/dns.c" "$net/route.c" ../../core/q9k_string.c
bsd="$rt/paramblock"
program sntp -I"$bsd/SPF/BSD" "$bsd/resolver.c" "$bsd/sockets.c" ../../../manager/network/paramblock/sntp.c
program ping -I"$bsd/SPF/BSD" "$bsd/resolver.c" ../../../manager/network/paramblock/ping.c
if [ -n "${Q9_TLS_ROOTS:-}" ]; then
    python3 build_tls.py --out "$out" --tools "$tools" --wolfssl "${Q9_WOLFSSL:?}" --roots "$Q9_TLS_ROOTS"
else
    program wget -I"$bsd/SPF/BSD" "$bsd/resolver.c" "$bsd/sockets.c" ../../../manager/network/paramblock/wget.c
fi
peer_flag=
if [ "${Q9_NETCHECK_SERIAL:-0}" = 1 ]; then peer_flag=-DQ9_NETCHECK_SERIAL; fi
program netcheck -I"$bsd/SPF/BSD" "$bsd/resolver.c" "$bsd/sockets.c" $peer_flag -I. ../../../manager/network/paramblock/netcheck.c
program netget ../../../manager/network/paramblock/netget.c ../../core/q9k_module.c
if [ "${Q9_TEST_WIFI_SD:-0}" = 1 ]; then
    program ptytest ../../../manager/pkman/tests/pty_program.c
    program bsdtest -I"$bsd/SPF/BSD" "$bsd/resolver.c" "$bsd/sockets.c" ../../../manager/network/tests/bsd_program.c
    program streamtest ../../../manager/network/tests/stream_program.c
fi
if [ "${Q9_RAM_SOCKETS:-0}" = 1 ] || [ "${Q9_TEST_WIFI_SD:-0}" = 1 ]; then
    program socksetup ../../../manager/network/paramblock/socksetup.c
    program q9term ../../../manager/network/paramblock/q9term.c
fi
program tcpecho ../../../manager/network/paramblock/tcpecho.c
python3 network_files.py "$out" "$tools"
if [ "${1:-}" = network ]; then exit 0; fi
if [ "${Q9_NETCHECK_SERIAL:-0}" = 1 ]; then
    program netsetup ../../../manager/network/paramblock/netsetup.c
fi
python3 window_scripts.py "$video/winman/fonts" "$out/window_scripts.inc"
. ./modules.sh
build_module picprobe 0x0c01 picprobe.c
build_module vidpi 0x0e01 -DQ9A_DRIVER_MODULE driver_entry.S "$video/bcm/display.c" \
    "$video/bcm/framebuffer.c" ../../core/q9k_string.c
build_module winman 0x0e01 driver_entry.S "$video/winman/winman.c" ../../core/q9k_string.c
sd=../../../driver/block/sd
build_module sdpi 0x0e01 -Iinclude -DQ9_SD_READ_ONLY="${Q9_SD_READ_ONLY:-0}" driver_entry.S "$sd/pi_zero/sdhost.c" "$sd/bcm/sdhost.c" ../../core/q9k_string.c
PYTHONPATH=../../../tools python3 - "$out" <<'PYBOOT'
from pathlib import Path
import sys
from q9build.bom import expand
out = Path(sys.argv[1])
for name, section in [('bootmods', 'zero_loader'), ('startup.mods', 'core'), ('recovery.mods', 'recovery')]:
    (out/name).write_bytes(b''.join((out/(m+'.mod')).read_bytes()
                                   for m in expand('pizero', section)))
PYBOOT
cp "$video/winman/fonts/console.fnt" "$out/console.fnt"
(cd "$out" && "${prefix}objcopy" -I binary -O elf32-littlearm -B arm \
        --rename-section .data=.rodata.boot,alloc,load,readonly,data,contents \
        --set-section-alignment .data=8 console.fnt console.fnt.o)
set -- -mcpu=arm1176jzf-s -marm -mfloat-abi=soft -mno-unaligned-access \
    -ffreestanding -fno-builtin -fno-stack-protector -ffunction-sections -fdata-sections \
    -I"$out" -I../../../lib/q9rt/paramblock -I../../native -I"$tools/SYSTEM" \
    -Wall -Wextra -Werror -Os -g -I. -I../../core -I../../paramblock -I../../../include \
    -DQ9X_FRAME_WORDS=32U -DQ9X_MODULE_SYNC=$sync
if [ -n "${Q9_BOOT_DEBUG:-}" ]; then set -- "$@" "-DQ9_BOOT_DEBUG=$Q9_BOOT_DEBUG"; fi
fat=../../../manager/fatfm
build_loader() {
    loader=$1
    map=$1
    if [ "$loader" = kernel ]; then map=loader; fi
    shift
    "${prefix}gcc" "$@" -Iinclude -I../../../driver/usb/bcm -DQ9_SD_READ_ONLY=1 -DZEPHYR_CONFIG_OVERRIDE=fatfs_config.h \
        "-DQ9_BOOT_DIRECTORY=\"${Q9_DD_SUBDIR:+$Q9_DD_SUBDIR/}\"" -Wa,-I"$out" \
        boot.S boot.c zero.c "$sd/pi_zero/device.c" "$sd/common/sdhost.c" \
        "$fat/vendor/ff.c" "$fat/string.c" ../../core/q9k_string.c ../../core/q9k_module.c \
        ../../core/q9k_moddir.c ../../paramblock/q9k_fmt.c -nostdlib -Wl,--gc-sections \
        -T boot.ld -Wl,-Map,"$out/$map.map" -lgcc -o "$out/$loader.elf"
}
build_system() {
    if [ "${Q9_UART_UPDATE:-0}" = 1 ]; then set -- "$@" -DQ9_UART_UPDATE; fi
    set -- "$@" -DZEPHYR_CONFIG_OVERRIDE=fatfs_config.h -DQ9_BOOT_LONG_NAMES \
        "-DQ9_BOOT_DIRECTORY=\"${Q9_DD_SUBDIR:+$Q9_DD_SUBDIR/}\""
    # Read-only LFN mode retains FatFs's unused directory output helper.
    "${prefix}gcc" "$@" -Wno-unused-function -c "$fat/vendor/ff.c" -o "$out/bootfat.o"
    set -- "$@" "$out/bootfat.o" "$fat/vendor/ffunicode.c" "$fat/string.c" sd.c ../../../manager/network/paramblock/net.c
    for dir in ../../core ../../paramblock; do
        for unit in $(cat "$dir/sources.txt"); do
            set -- "$@" "$dir/$unit.c"
        done
    done
    usb=../../../driver/usb/bcm
    # TinyUSB at the revision of tinyusb.rev, fetched once into the build folder like the
    # ARM64 build does; Q9_TINYUSB_ROOT selects an existing checkout instead.
    tiny=${Q9_TINYUSB_ROOT:-$out/deps/tinyusb}
    revision=$(cat "$usb/tinyusb.rev")
    if [ ! -f "$tiny/src/tusb.c" ]; then
        mkdir -p "$tiny"
        git -C "$tiny" init -q
        git -C "$tiny" fetch -q --depth 1 https://github.com/hathach/tinyusb.git "$revision"
        git -C "$tiny" checkout -q --detach FETCH_HEAD
    fi
    if [ "$(git -C "$tiny" rev-parse HEAD 2>/dev/null || true)" != "$revision" ]; then
        echo "TinyUSB in $tiny is not at $revision (driver/usb/bcm/tinyusb.rev)" >&2
        exit 1
    fi
    set -- "$@" -fno-strict-aliasing -Iinclude -I"$usb" -I"$tiny/src" "$usb/device.c" ../../core/q9k_memmove.c -Wl,--wrap=dcd_event_handler
    if [ "${Q9_NETCHECK_SERIAL:-0}" = 1 ]; then
        [ -n "${Q9_USB_SERIAL_ID:-}" ] && [ "${Q9_WIFI_SD_PROFILE:-0}" = 1 ] || exit 1
        set -- "$@" -DQ9_NETCHECK_SERIAL
    fi
    if [ "${Q9_WIFI_SD_PROFILE:-0}" = 1 ]; then
        [ "${Q9_DD_SUBDIR:-}" = ZERO ] || { echo "Wi-Fi profile requires isolated ZERO root" >&2; exit 1; }
        set -- "$@" -DQ9_WIFI_SD_PROFILE
    fi
    if [ "${Q9_WIFI_TEST:-0}" = 1 ]; then set -- "$@" -DQ9_WIFI_TEST; fi
    case ${Q9_USB_SERIAL_ID:-} in
        '') ;;
        single) set -- "$@" -DQ9_USB_SERIAL_ID=0 ;;
        ????????)
            case $Q9_USB_SERIAL_ID in *[!0-9a-fA-F]*) echo "Invalid USB VID/PID" >&2; exit 1;; esac
            set -- "$@" "-DQ9_USB_SERIAL_ID=0x${Q9_USB_SERIAL_ID}U" ;;
        *) echo "Expected eight hex digits for USB VID/PID" >&2; exit 1 ;;
    esac
    if [ -n "${Q9_USB_SERIAL_ID:-}" ]; then
        # Apply the fixed-speed legacy FTDI quirk to the build output
        # only. Leave the pinned TinyUSB checkout unchanged.
        cdc="$tiny/src/class/cdc"
        patch -s -f -o "$out/cdc_host.c" "$cdc/cdc_host.c" < "$usb/us232.patch"
        set -- "$@" -I"$cdc" "$out/cdc_host.c"
    fi
    # QEMU exposes a fixed device ID pin and models host transfers through DMA.
    # Never package the emulator host profile as an installable USB update.
    if [ "${Q9_TEST_USB_HOST:-0}" = 1 ]; then
        if [ "${Q9_TEST_WIFI_SD:-0}" = 1 ]; then
            set -- "$@" -DQ9_TEST_WIFI_SD -Wa,-I"$out" test_wifi_sd.c
        fi
        set -- "$@" -DQ9_USB_TEST_HOST -DCFG_TUH_DWC2_DMA_ENABLE=1
        if [ "${Q9_USB_SERIAL_ID:-}" = 04036001 ]; then
            set -- "$@" test_us232.c -Wl,--wrap=tuh_descriptor_get_device_local
        fi
    fi
    set -- "$@" -DQ9_USB_OTG "$usb/host.c" "$usb/../../input/hid.c"
    set -- "$@" -DQ9_USB_BLUETOOTH "$usb/bluetooth.c" ../../../driver/bluetooth/usb_hci.c
    for source in $(cat "$usb/sources.txt") host/usbh.c host/hub.c class/hid/hid_host.c portable/synopsys/dwc2/hcd_dwc2.c; do
        set -- "$@" "$tiny/src/$source"
    done
    "${prefix}gcc" "$@" ../../native/kernel_header.S "$out/console.fnt.o" windows.c entry.S cpu.c zero.c console.c selftest.c -nostdlib -Wl,--gc-sections -T kernel.ld \
        -Wl,-Map,"$out/kernel.map" -lgcc -o "$out/system.elf"
    "${prefix}objcopy" -O binary "$out/system.elf" "$out/kernel.mod"
    PYTHONPATH=../../../tools python3 package_kernel.py "$out" "${prefix}nm"
}
build_system "$@"
build_loader kernel "$@"
if [ "${Q9_TEST_USB_HOST:-0}" = 1 ]; then
    if [ "${Q9_TEST_WIFI_SD:-0}" = 1 ] && [ "${Q9_NETCHECK_SERIAL:-0}" = 1 ]; then
        build_loader ram "$@" -DQ9_RAM_SYSTEM -DQ9_RAM_NETGET
        build_loader terminal "$@" -DQ9_RAM_SYSTEM -DQ9_RAM_SOCKETS
    fi
    exit 0
fi
"${prefix}objcopy" -O binary "$out/kernel.elf" "$out/kernel.img"
"${prefix}size" "$out/kernel.elf"
python3 ../../../tools/image/update_tool.py pack --board 0 "$out/kernel.img" "$out/q9zero.q9u"
if [ "${Q9_UART_UPDATE:-0}" = 1 ] || [ -n "${Q9_USB_SERIAL_ID:-}" ]; then
    if [ "${Q9_RAM_SSH:-0}" = 1 ]; then
        python3 build_ssh.py --out "$out" --tools "$tools" --wolfssl "${Q9_WOLFSSL:?}" --wolfssh "${Q9_WOLFSSH:?}"
        set -- "$@" -DQ9_RAM_SSH
    elif [ "${Q9_RAM_SOCKETS:-0}" = 1 ]; then
        set -- "$@" -DQ9_RAM_SOCKETS
    elif [ "${Q9_NETCHECK_SERIAL:-0}" = 1 ]; then set -- "$@" -DQ9_RAM_NETGET; fi
    build_loader ram "$@" -DQ9_RAM_SYSTEM
    "${prefix}objcopy" -O binary "$out/ram.elf" "$out/ram.img"
    python3 ../../../tools/image/update_tool.py pack --board 0 "$out/ram.img" "$out/system.q9u"
fi
if [ "${Q9_ZERO_SSH:-0}" = 1 ] && [ "${Q9_RAM_SSH:-0}" != 1 ]; then
    sh build.sh ssh
fi
python3 build_tools.py "$out" "$tools"
