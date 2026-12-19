# Shared by the development and packaged launchers.
"${Q9R_QEMU:-qemu-system-riscv64}" -machine virt -cpu rv64 -m 128M -bios none \
    -kernel "$out/q9riscv64.elf" -nographic \
    -global virtio-mmio.force-legacy=false -device virtio-serial-device \
    -chardev "socket,id=dw,host=127.0.0.1,port=$port" -device virtconsole,chardev=dw
