# First boot on the 2006 Mac Pro

## Boot protocol

- **Dell.** `uefi/build.sh` links `q9x64.efi` as an x86-64 PE32+ application. `uefi/boot.c` selects a linear XRGB framebuffer through GOP, reserves `0x100000` through `0x77ffff` and allocates a separate SATA staging buffer below 4 GiB. It converts the final EFI memory descriptors to Multiboot v1 memory ranges, supplies a boot-stream module and Q9-specific video and SATA fields, and retries a stale `ExitBootServices` key once. The EFI trampoline installs its own GDT and stack, leaves long mode, disables paging and enters the flat 32-bit stage at `0x200000` with the handoff address in `EBX`.
- **Mac Pro.** `q9ia32.efi` is a PE32 IA32 application. It uses the same EFI map and handoff code and enters the existing standalone 32-bit stage with its embedded kernel-first `q9boot` stream. The Mac profile requires no Q9 SATA partition. On firmware that offers GOP it uses the existing GOP path. With Apple EFI it can read a 32-bit framebuffer aperture through Apple Framebuffer Info and use a 1024×768 viewport with the firmware's actual pitch. The preferred PE load address is 256 MiB. IA32 OVMF had loaded the default-base image at 4 MiB, inside the range Q9 needs to reserve. [IA32 EFI calling convention](https://uefi.org/specs/UEFI/2.9_A/02_Overview.html) · [Apple framebuffer protocol definition](https://raw.githubusercontent.com/acidanthera/OpenCorePkg/master/Include/Apple/Protocol/AppleFramebufferInfo.h)
- **Kernel.** `usb_entry.S` stages the boot stream at `0x600000`, installs the 32-bit shim at `0x100000`, copies the sealed Q9 kernel to `0x400000` and transfers control to the shim with Multiboot magic `0x2badb002` in `EAX`. `entry.S` checks CPUID for long mode, establishes a 64 GiB identity map with 2 MiB pages, switches to 64-bit execution, sets a kernel stack and calls `pc_boot`. `boot.c` validates the map and probes the top usable page before `kernel/native/main.c` starts Q9. The native path uses a PIT/8259 ticker, TSC calibration, PC PCI configuration ports and a COM1 serial mirror. Its USB keyboard driver targets xHCI. Input on the Mac Pro's built-in USB controller and operation of its legacy timer path remain hardware checks.

The direct IA32 loader is the shortest route because it reuses the Q9 handoff and consumes the sealed Q9 stream directly. GRUB `i386-efi` is a candidate for chainloading the IA32 app from media the firmware discovers. Its Linux loader would require a separate Q9 adapter to replace this handoff. Published MacPro1,1 reports describe USB boots through IA32 GRUB and differences between machines in which media appear in Startup Manager. The Q9 USB image still needs that check on this machine. [MacPro1,1 USB boot report](https://blog.sergem.net/boot-ubuntu-18-04-1-live-usb-on-macpro-11/) · [Startup Manager troubleshooting report](https://apple.stackexchange.com/questions/476769/mac-pro-1-1-linux-boot-issue)

## Build and emulator check

Run from the Q9-OS worktree root with the sibling Q9-Tools checkout, Python 3, Homebrew LLVM tools, `ld.lld`, `lld-link` and QEMU. The first build used Q9-Tools `5a87259`. Use a new build directory to preserve a previously generated image.

```sh
out=build/macpro11
Q9_X64_MACPRO11=1 sh kernel/ports/x86_64/build.sh "$out"
sh kernel/ports/x86_64/uefi/build.sh "$out" ia32
python3 kernel/ports/x86_64/uefi/macpro_image.py "$out/q9ia32.efi" "$out/q9-macpro11.img"
python3 kernel/ports/x86_64/test_macpro11.py "$out/q9-macpro11.img" /opt/homebrew/share/qemu
```

The image contains a protective MBR, primary and backup GPT tables and one FAT32 EFI System Partition starting at LBA 2048. Its only file is `EFI/BOOT/BOOTIA32.EFI`. The loader includes the stage, shim and Q9 stream. Use `q9-macpro11.img` for EFI testing. The shared build also emits `q9-usb.img` for BIOS boot.

QEMU with IA32 OVMF and the `Conroe` CPU model discovered the image over emulated USB and reached the x86-64 Q9 shell. `mfree -s` reported 1006.00 MB across three segments on a 1 GiB guest. The test captured a populated 1024×768 framebuffer. The x64 OVMF regression also passed at 3840×2160, 1920×1080 and 1024×768, including native SATA readback, Ethernet and Files. This exercises OVMF's GOP path. The Apple framebuffer protocol, Startup Manager and actual Mac peripherals require the physical boot.

## First physical boot

1. Boot the Mac Pro's current OS and collect its model, firmware, CPU, installed RAM, GPU, SATA and Ethernet details. On macOS, run `system_profiler SPHardwareDataType SPDisplaysDataType SPMemoryDataType SPSerialATADataType SPPCIDataType SPEthernetDataType` and `diskutil list`. `ioreg -l -p IODeviceTree | grep firmware-abi` can report `EFI32`. If Linux is already available, collect `lspci -nnk`, `lsblk -o NAME,SIZE,MODEL,FSTYPE,MOUNTPOINT` and `free -h`. Record both Ethernet PCI IDs, subsystem IDs and revisions. Apple lists a GeForce 7300 GT as the original standard GPU, and other cards were available. Check the installed GPU and whether it shows the Apple boot picker. [Apple Mac Pro developer note](https://leopard-adc.pepas.com/documentation/HardwareDrivers/Conceptual/Mac_Pro_0704/Articles/arch.html)
2. On the Studio, plug in a disposable USB stick. Use `diskutil list external physical` and `diskutil info /dev/diskN` to verify the device and capacity. Substitute its identifier for `diskN` below. These commands overwrite the selected USB stick. Keep the Mac Pro's internal disk out of the preparation process.

   ```sh
   diskutil unmountDisk /dev/diskN
   sudo dd if=build/macpro11/q9-macpro11.img of=/dev/rdiskN bs=4m
   diskutil eject /dev/diskN
   ```

3. Connect the display and a wired USB keyboard directly to the Mac Pro. Insert the prepared stick, power on while holding Option (Alt), and select its **EFI Boot** entry. Record whether the boot picker lists the stick, whether Q9 displays its startup message and whether `q9$` appears. [Apple Startup Manager key combinations](https://support.apple.com/en-us/102603)
4. If keyboard input works in Q9, run `mfree -s` and `mdir`. Record the available memory, console behavior and any faults after the prompt. Photograph any firmware error or the banner. The firmware keyboard working in Startup Manager does not establish native Q9 keyboard support. If the kernel comes up and the built-in keyboard path is absent, a Q9-compatible PCIe xHCI controller is an option for the next test.
5. If the USB entry is missing, record the GPU and Boot ROM version and try another direct USB port. If known-good IA32 EFI media appears while this stick does not, test chainloading `BOOTIA32.EFI` through that medium or use a spare SATA drive. If the loader reports a framebuffer failure, record the installed graphics card, display and connection. First boot needs a firmware-provided linear framebuffer at least 1024×768 with 32-bit pixels below 4 GiB. If it reports a reservation failure, record the firmware revision so the low-memory map can be diagnosed.

## Ethernet after physical first light

For the first network loop, try a small IA32 iPXE or GRUB loader on local media. Verify link and device discovery on each actual Ethernet port and serve the tested IA32 Q9 application from the Studio over the direct cable. Publishing a freshly built EFI app initially carries the new kernel and its matching modules together. Test firmware packet support first, then an iPXE native driver or a temporary Linux-based loader if firmware networking is unavailable. Keep the locally bootable image available during this work. A successful run is a rebuild on the Studio, a reboot of the Mac Pro and execution of the new kernel without swapping sticks. [iPXE chainloading](https://ipxe.org/howto/chainloading)

The reported MacPro1,1 Ethernet family is Intel 80003ES2LAN. Q9's current `driver/network/e1000/e1000.c` accepts `8086:100e` for QEMU and `8086:1502` for the Dell 82579. Use the actual PCI IDs to decide how much can be reused. Verify BARs, MAC/PHY initialization, DMA address limits and TX/RX descriptor behavior for the identified controller. Confirm simple frame round trips before enabling interrupts. The QEMU e1000 test exercises a different device. [MacPro1,1 Linux PCI probes](https://github.com/linuxhw/LsPCI/tree/master/Desktop/Apple/MacPro1/MacPro1%2C1)
