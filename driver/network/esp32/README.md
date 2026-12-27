# ESP32 Wi-Fi station

The Q9 side uses the existing native driver operations in station.c.
Each instance needs a zero-initialized esp_sta in byte-addressable RAM.
Keep that allocation pinned while callbacks can run. The Q9 consumer
receives Ethernet frames without an FCS. Each direction has two slots
and one producer and consumer. Release/acquire publication transfers
ownership. A link change invalidates queued frames and requires another
Q9D_STATUS before traffic resumes. RX overflow drops the new frame.
TX pressure retains the queued frame for another poll.

## ESP32 dual-core profile

With Q9E_RADIO=1, core 0 runs the ESP-IDF station worker under its single-core
scheduler. Core 1 runs the same Q9 kernel sources as the normal ESP32 profile.
The SDK owns the Wi-Fi receive callback and releases incoming buffers immediately
after copying. No lwIP station is attached. Q9 owns DHCP, routing, ICMP and TCP.
The ABI boundary uses shared RAM at 0x3ffcb000 through 0x3ffccfff for frames,
control requests, timestamps and transient join fields. Worker and Q9 heaps
exclude that range. CPU0 stays in IRAM during CPU1 cache setup.

The radio image uses a different flash layout. Back up the entire 4 MiB before
switching profiles. RBF starts at 0x110000. For a write, core 1 waits in IRAM with its flash cache
disabled while core 0 erases and writes the requested block through ESP-IDF.
Q9 flushes the cache and verifies the result. Allow writes to finish before
removing power. A full image flash replaces the disk and saved profile.
Do not use ddsync or an ordinary Q9Boot update to switch profiles.

With an activated ESP-IDF v5.5.1 build environment and Q9E_CC pointing at
Xtensa GCC, run `Q9E_RADIO=1 python build_all.py` in kernel/ports/esp32.
Use a clean build when switching profiles. The radio image includes vendor
libraries. The default bare-metal build does not require the SDK.

At the serial shell, run `wifijoin save` once on a trusted connection with
local echo and recording disabled. The hidden prompts accept a 2.4 GHz
network name and WPA2 passphrase. UART carries input in clear text. After
DHCP succeeds, Q9 saves and verifies the SSID and derived 32-byte key in
`/dd/SYS/ESP32.PMK` using the shared Q9 profile format. The passphrase
is discarded. The checksum detects corruption. Flash is unencrypted and
anyone with read access can reuse the key.

Startup runs `wifijoin auto` in the radio image. The shell can appear before
DHCP completes. Check `netstat` for `netip up` and run `ping` for the gateway.
With no profile, startup skips joining and plain `wifijoin` prompts for a
temporary connection. To disconnect and disable automatic reuse, run
`wifijoin off` then `del /dd/SYS/ESP32.PMK`. Deletion does not securely erase
flash. Repeat enrollment to replace a profile.

The station disables modem sleep to reduce receive bursts on its two-frame
queue. This increases idle power consumption. During initial address
acquisition, the worker rejoins Wi-Fi after one failed DHCP round with no
incoming frames, or two failed rounds if other traffic arrives. Recovery
uses the current station configuration and leaves the saved profile alone.

The resident Q9 service runs on core 0 with one TCP slot, one UDP slot
and two DNS cache entries. It also keeps 32 compact TIME_WAIT records
so completed connections can release the TCP slot while late packets
are still acknowledged. Programs use the shared `q9socket.h` API and
`/sock`. The radio build maps the parameter-block sockman and sock descriptor
from flash. Each open path has its own state. The ESP32 adapter copies one
nonblocking job at a time through a 512-byte slot in reserved shared DRAM.
Core 0 calls the same netip path entry as other ports. Retry EAGAIN after
yielding. Serial-paired binds and connects are unsupported.

Changing the boot module list requires a matching radio image and bootfile.
The existing fixed-bank updater requires matching module lists. The normal
ddsync allocation also exceeds the free RAM on a WROOM running this profile.

## Validation

For a bench build set `Q9E_SOCKPROBE=1` alongside `Q9E_RADIO=1`. Once
online, `sockprobe` checks control stats, dup, close and interface status.
With `sockprobe <IPv4> <port>`, supply a trusted echo peer listening on
both UDP and TCP on the same port. It must return the four bytes received
over each protocol unchanged. The probe initiates both connections and
does not start a listener on the board.

Run `sh driver/network/esp32/test.sh` from Q9-OS for mock SDK tests.
Setting Q9E_CC and ESP32_SDK to Xtensa GCC and the Arduino esp32-arduino-libs
target directory also checks compilation and partial linking.

The IDF project in tests/live can run separately without Q9_LOADER for
radio bring-up. This replaces the Q9 shell with a temporary test harness.
It uses the same station driver and Q9 network sources. Run verify.py with
the serial path for a count-only scan or add --join for hidden local input.
Only allowlisted status lines are printed. In the combined build the loader
is embedded and the radio worker replaces the standalone harness.
