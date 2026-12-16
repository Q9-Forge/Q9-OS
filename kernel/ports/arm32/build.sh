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
python3 window_scripts.py "$video/winman/fonts" "$out/window_scripts.inc"
build_module() {
    name=$1 kind=$2
    shift 2
    "${prefix}gcc" -mcpu=arm1176jzf-s -marm -mfloat-abi=soft -mno-unaligned-access \
        -ffreestanding -nostdlib -fpic -msingle-pic-base -mpic-register=r9 \
        -mno-pic-data-is-text-relative -fno-jump-tables -Os -Wall -Wextra -Werror \
        -Wl,--emit-relocs -T module.ld -I../../../include "$@" -lgcc -o "$out/$name.elf"
    python3 pack_module.py "$out/$name.elf" "$out/$name.mod" "$kind"
}
. ./modules.sh
build_module picprobe 0x0c01 picprobe.c
build_module vidpi 0x0e01 -DQ9A_DRIVER_MODULE driver_entry.S "$video/bcm/display.c" \
    "$video/bcm/framebuffer.c" ../../core/q9k_string.c
build_module winman 0x0e01 driver_entry.S "$video/winman/winman.c" ../../core/q9k_string.c
sd=../../../driver/block/sd
build_module sdpi 0x0e01 -Iinclude -DQ9_SD_READ_ONLY="${Q9_SD_READ_ONLY:-0}" driver_entry.S "$sd/pi_zero/device.c" "$sd/common/sdhost.c" ../../core/q9k_string.c
cat "$out/sdpi.mod" "$out/picprobe.mod" "$out/vidpi.mod" "$out/winman.mod" > "$out/bootmods"
cp "$video/winman/fonts/console.fnt" "$out/console.fnt"
(cd "$out" && "${prefix}objcopy" -I binary -O elf32-littlearm -B arm \
        --rename-section .data=.rodata.boot,alloc,load,readonly,data,contents \
        --set-section-alignment .data=8 console.fnt console.fnt.o)
set -- -mcpu=arm1176jzf-s -marm -mfloat-abi=soft -mno-unaligned-access \
    -ffreestanding -fno-builtin -fno-stack-protector -ffunction-sections -fdata-sections \
    -I"$out" -I../../../lib/q9rt/paramblock -I../../native -I"$tools/SYSTEM" \
    -Wall -Wextra -Werror -Os -g -I. -I../../core -I../../paramblock -I../../../include \
    -DQ9X_FRAME_WORDS=32U -DQ9X_MODULE_SYNC=$sync
fat=../../../manager/fatfm
build_loader() {
    "${prefix}gcc" "$@" -Iinclude -I../../../driver/usb/bcm -DQ9_SD_READ_ONLY=1 -DZEPHYR_CONFIG_OVERRIDE=fatfs_config.h \
        "-DQ9_BOOT_DIRECTORY=\"${Q9_DD_SUBDIR:+$Q9_DD_SUBDIR/}\"" -Wa,-I"$out" \
        boot.S boot.c zero.c "$sd/pi_zero/device.c" "$sd/common/sdhost.c" \
        "$fat/vendor/ff.c" "$fat/string.c" ../../core/q9k_string.c ../../core/q9k_module.c \
        ../../core/q9k_moddir.c ../../paramblock/q9k_fmt.c -nostdlib -Wl,--gc-sections \
        -T boot.ld -Wl,-Map,"$out/loader.map" -lgcc -o "$out/kernel.elf"
}
build_system() {
    for dir in ../../core ../../paramblock; do
        for unit in $(cat "$dir/sources.txt"); do
            set -- "$@" "$dir/$unit.c"
        done
    done
    set -- "$@" -DZEPHYR_CONFIG_OVERRIDE=fatfs_config.h "$fat/vendor/ff.c" "$fat/string.c" sd.c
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
    set -- "$@" -fno-strict-aliasing -Iinclude -I"$usb" -I"$tiny/src" "$usb/device.c" -Wl,--wrap=dcd_event_handler
    # QEMU exposes a fixed device ID pin and models host transfers through DMA.
    # Never package the emulator host profile as an installable USB update.
    if [ "${Q9_TEST_USB_HOST:-0}" = 1 ]; then
        set -- "$@" -DQ9_USB_TEST_HOST -DCFG_TUH_DWC2_DMA_ENABLE=1
    fi
    set -- "$@" -DQ9_USB_OTG "$usb/host.c" "$usb/../host/hid.c"
    for source in $(cat "$usb/sources.txt") host/usbh.c host/hub.c class/hid/hid_host.c portable/synopsys/dwc2/hcd_dwc2.c; do
        set -- "$@" "$tiny/src/$source"
    done
    "${prefix}gcc" "$@" ../../native/kernel_header.S "$out/console.fnt.o" windows.c entry.S cpu.c zero.c console.c selftest.c -nostdlib -Wl,--gc-sections -T kernel.ld \
        -Wl,-Map,"$out/kernel.map" -lgcc -o "$out/system.elf"
    "${prefix}objcopy" -O binary "$out/system.elf" "$out/kernel.mod"
    PYTHONPATH=../../../tools python3 package_kernel.py "$out" "${prefix}nm"
}
build_system "$@"
build_loader "$@"
[ "${Q9_TEST_USB_HOST:-0}" != 1 ] || exit 0
"${prefix}objcopy" -O binary "$out/kernel.elf" "$out/kernel.img"
"${prefix}size" "$out/kernel.elf"
python3 ../../../tools/image/update_tool.py pack --board 0 "$out/kernel.img" "$out/q9zero.q9u"
python3 build_tools.py "$out" "$tools"
