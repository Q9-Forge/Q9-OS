# Pi 400 memory profiles and drawing benchmarks

Pi 400 SD builds default to `Q9A_MMU=identity`, enabling the MMU and CPU
instruction and data caches. Use `Q9A_MMU=off` for the uncached fallback.
Embedded Pi builds require `off`. Both SD builds use the
same kernel, device modules and commands. The loader selects the memory
profile. Build both from the same revision with the normal Pi dependencies
configured. From `kernel/ports/arm64` run

```sh
export Q9_TOOLS_ROOT="$PWD/../../../../Q9-Tools"
export Q9_TINYUSB_ROOT="$PWD/build/deps/tinyusb"
for mode in off identity; do
    b=build/pi400-$mode
    Q9A_BOARD=pi400 Q9A_BOOT_SOURCE=sd Q9A_MMU=$mode sh build.sh "$b"
    python3 pi400/native/ram_trial.py "$b"
done
cmp build/pi400-off/q9boot build/pi400-identity/q9boot
python3 tests/usb/update_jump_test.py
```

## Test a build without replacing the SD boot files

Use an existing Q9 SD system with compatible commands and startup files.
The optional `ram_trial.py` tool links an in-memory boot stream into a
USB update packet. It replaces the SD reader for the initial load only.
The stream fits between 1 and 1.5 MiB and is copied to staging before
the kernel populates the module pool. The normal SD filesystem supplies
startup, applications and data after the kernel starts.

Save work before switching profiles. Run `update` at the Q9 shell and use
the Mac sender within 60 seconds, with other serial applications disconnected.

```sh
python3 pi400/native/update_tool.py send build/pi400-identity/ram-trial.q9u
```

Repeat with `pi400-off` for the baseline. A power cycle returns to the SD
boot configuration. A permanent [SD installation](INSTALL.md) must include
the matching loader and device modules, particularly the USB host, platform
and maintenance modules. An older keyboard driver rejects the cached profile.

## Cold boot

The Pi 400 SD loader and sdpi driver share the EMMC2 clock query. Both
send a four-byte clock ID and reserve eight bytes for the reply, following
the [Pi mailbox interface](https://github.com/raspberrypi/firmware/wiki/Mailbox-property-interface#get-clock-rate).
If the configured rate is unavailable or outside the SD host's supported
range, the driver asks for the measured rate. It rejects unusable replies
from both queries before setting the SD clock divider.

With the same config.txt and 8 GB card, the previous loader booted with
August 20, 2025 firmware but reported `SD: EMMC2 clock unavailable` with
May 21, 2026 firmware. The revised loader and sdpi module cold-booted with
the May firmware and passed 50 command directory listings and 50 startup
file reads over USB serial. Update both q9pi400.img and q9boot together.
The loader initializes SD before activating the MMU and caches.

## ARM clock at startup

The Pi platform module requests the lower of the firmware's maximum ARM
rate and the Pi 400's rated 1.8 GHz at each startup. It uses the
[firmware clock properties](https://github.com/raspberrypi/firmware/wiki/Mailbox-property-interface#set-clock-rate).
Firmware retains control of voltage and throttling. If the query fails or
firmware rejects the request, startup continues at the firmware-selected
rate. The request also applies to uncached builds. Q9 makes no periodic
clock adjustments, so idle power consumption may increase.

Recent firmware can enable [initial_turbo](https://www.raspberrypi.com/documentation/computers/config_txt.html#overclocking-options)
for the first 60 seconds. A USB update restarts Q9 without restarting
that firmware timer. For comparable measurements, wait until Q9 uptime
exceeds 60 seconds before running gfxbench. A temporary diagnostic on
the Pi 400 measured 600 MHz after boost expired and 1.8 GHz after the
clock request. In the same session the full-frame rate went from 114 to
340 operations per second.

Run the host clock policy test from kernel/ports/arm64 with

```sh
cc -std=c11 -Wall -Wextra -Werror tests/boot/pi400_clock_test.c -o build/pi400_clock_test
build/pi400_clock_test
```

## Measure

Use the same HDMI display, font settings and workload in both runs.
The first command selects the 80×24 layout. The benchmark clears /w1.
Run from the serial shell to keep the output separate from the timed display.

```sh
window /w1 80
gfxbench
wstack
gfxbench stack
```

Each sample lasts at least 100 Q9 ticks (one second). Text writes change
79 glyphs per operation. Scrolling writes 78 glyphs followed by CR and LF.
The graphics tests present each filled rectangle or full 320×200 indexed
frame. A frame uses twenty 10-row block transfers plus a present command,
keeping each write within the 4096-byte limit. The stack test warms up
once and cycles through all four windows using the Select display code.
It finishes on /w1. Rates count completed operations, independent of
monitor refresh. The command prints integer rates and raw counts. For
fractional rates use operations × 100 / ticks, times 79 for text.

## Pi 400 results

These historical medians predate the ARM clock request. Both profiles ran
three times on the same Pi 400 from /t0 with identical q9boot streams
using the RAM trial above.

| Completed operations per second | Off | Cached | Speedup |
| --- | ---: | ---: | ---: |
| Text characters | 7,900 | 306,678 | 38.8× |
| Scrolled lines | 13.64 | 194 | 14.2× |
| 128×64 fills | 13.73 | 785 | 57.2× |
| 320×200 frames | 2.08 | 114 | 54.7× |
| Focus changes in wstack | 26.17 | 1,076 | 41.1× |

The CPU caches are on-chip. Seven 4 KiB translation tables occupy 28 KiB
inside the existing 16 MiB boot reservation. No tables are allocated per
window or process. The cached loader rounds usable RAM ranges inward to
2 MiB boundaries, so the firmware memory map can affect usable capacity.

## Copy and sprite benchmarks

The last two `gfxbench` samples alternate between two 128×64 source
rectangles and upload a 32×32 sprite with a transparent background,
respectively. Each operation includes a Present. The sprite test sends
all 1,024 indices each time. The copy sends only the command.

Each column below is one run of gfxbench started at 73 seconds of Q9
uptime on the same Pi 400 with May 2026 firmware, cached SD boot and
/w1 in 80×24 mode. The baseline used a firmware reboot. Only platform.mod
changed in q9boot between the baseline and the two revised runs.

| Operations per second | Before | After USB update | After firmware reboot |
| --- | ---: | ---: | ---: |
| Text characters | 308,258 | 888,039 | 894,438 |
| Scrolled lines | 196 | 539 | 629 |
| 128×64 fills | 787 | 2,351 | 2,347 |
| 320×200 frames | 114 | 340 | 340 |
| 128×64 copies | 829 | 2,496 | 2,489 |
| 32×32 sprites | 6,320 | 18,845 | 18,843 |

Earlier measurements compared a firmware reboot during startup boost
with a USB restart after boost expired. The previous platform module also
slowed down after a firmware reboot once the boost expired.

## Hardware boundary

- The Pi bootstrap owns memory discovery and the page tables. Device
  registers and the 0x600000000 PCIe aperture use privileged device memory.
  The GPU reservation and framebuffer use non-cacheable normal memory.
- The loader checks the 12–14 MiB shared block against the firmware memory
  map. The Pi USB host uses its first 256 KiB for xHCI DMA. The Pi platform
  uses the next page for synchronous firmware mailbox requests. TinyUSB
  uses FIFO transfers. SD data passes through the controller's FIFO.
- The Pi maintenance module quiesces DMA before running the uncached
  handoff. The trampoline drains the A72 caches and disables translation
  before overwriting the loader. The keyboard, mailbox and restart paths
  remain in their respective Pi code.
- The identity map preserves one shared address space with privileged
  bootstrap regions. It does not provide per-process isolation. WINMAN,
  SCF and gfxbench use no board-specific memory addresses or cache operations.
