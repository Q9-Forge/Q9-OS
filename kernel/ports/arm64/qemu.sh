# Shared by the development and packaged launchers.
qemu-system-aarch64 -machine virt,gic-version=2 -accel tcg -cpu cortex-a72 \
    -smp 1 -m 128M -kernel "$out/q9boot.elf" -nographic \
    -global virtio-mmio.force-legacy=false -device virtio-serial-device \
    -chardev "socket,id=dw,host=127.0.0.1,port=$port" -device virtconsole,chardev=dw
