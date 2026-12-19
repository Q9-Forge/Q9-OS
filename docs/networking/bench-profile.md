# Pi Zero W SD profile

**Local confirmation required.** The default build ignores profiles.
The initial hardware test used the hidden keyboard prompts. Q9 clears those buffers after the join and has no
supported way to export the radio's key. One fresh local entry is required.

## Placement and contents

Use `/Q9LOCAL/ZERO.PMK` on the first FAT32 partition, relative to the
mounted card root. The shared layout maps `ZERO` to the Zero's `/dd`.
The profile is a sibling of that directory. It is outside the bootfile
and the distribution. Another OS or an installation that maps the whole
partition to `/dd` can read it. No Mac Keychain item is involved.

The fixed 77-byte binary record is defined in `include/q9wifi_profile.h`.

| Offset | Bytes | Contents |
| --- | --- | --- |
| 0 | 8 | ASCII Q9PMK001 |
| 8 | 1 | Network name length, 1–32 bytes |
| 9 | 32 | Exact network name with zero padding |
| 41 | 32 | WPA2-Personal pairwise master key |
| 73 | 4 | CRC32 of bytes 0 through 72, little endian |

The offline encoder uses PBKDF2-HMAC-SHA1 with the network name as salt
and 4096 iterations. It accepts an 8–63 byte printable ASCII passphrase.
Only the name and derived key are stored. **The key grants network access.**
FAT provides no reliable per-user access control. There is no encryption,
tamper protection or hardware binding. CRC32 detects accidental corruption.
Anyone with card, raw disk or backup access can copy the key or replace
the profile. A cloned card will carry it too. Exclude the directory from
backups and images intended for sharing. Never list or log its contents.

## One-time enrollment

1. Confirm this exposure and installation at the time of action. Leave the
   live Pi running until then. After confirmation, stop the Pi safely and
   move the SD card to the Mac. Verify card identity and the shared layout.
2. Enter both fields once in a hidden local terminal prompt. Do not use
   chat, command arguments or environment variables. From the Q9-OS root,
   run `python3 tools/image/wifi_profile.py MOUNT_POINT` in a private Mac
   terminal, replacing MOUNT_POINT with the verified mounted card root.
   The writer requires a local `SAVE` confirmation and a matching second
   passphrase. Press Return at the confirmation prompt to cancel. The writer
   uses exclusive creation, sync and readback. It refuses to replace an
   existing file. No unattended enrollment command is enabled.
3. Install and verify a compatible `ZERO/q9boot` with
   `Q9_DD_SUBDIR=ZERO Q9_WIFI_SD_PROFILE=1`, keeping the prior bootfile as
   `ZERO/q9boot.old` and retaining the serial receiver. Validate loader
   compatibility first. Safely eject and return the card to the Zero.
4. The boot driver reads the record after a successful scan, validates it
   and tries the configured SSID even if the initial scan missed it. A
   missing or corrupt profile skips auto-join. Hidden keyboard entry
   remains a separate development option. Test two cold boots and run
   `ping` on each. No Mac or sender is needed for normal profile boots.

The present serial RAM image disappears on reset. Its embedded bootfile
does not overwrite either SD slot. An installed compatible SD bootfile
and a separate profile are both needed for standalone operation. The Zero driver holds a copy of the authorized binary profile in RAM
for reassociation until stop, reconfiguration or reset. It does not retain
manual passphrases. After link loss netd invalidates outstanding requests
and sockets. It asks the driver to reconnect if necessary and restarts DHCP.
Retries wait 1, 2, 4, 8, 16 and then 30 seconds between attempts. Programs
must reopen their sockets. The SSH supervisor rebinds its listener. A failed
initial firmware probe or scan still requires a restart.

## Removal

Power down safely, mount the card and delete only `Q9LOCAL/ZERO.PMK`.
Empty the card's Trash, verify absence, safely eject and restart. Deletion
prevents future automatic joins from that file. It cannot erase existing
copies or guarantee flash sanitization. Rotate the Wi-Fi passphrase to
invalidate exposed keys. A bootfile built without the option also ignores
the profile but leaves its contents on the card.

## Simulation

Run `python3 kernel/ports/arm32/test_wifi_sd.py` with the existing ARM32
cross tools, QEMU and mtools available. The test builds an emulator-only
fake station, creates a disposable FAT32 image with a public test vector,
boots it twice, runs DHCP and two shell pings against an in-memory peer on
each boot, then checks short, oversized, damaged and deleted profiles.
Run `python3 tools/image/tests/test_wifi_profile.py` to test terminal echo suppression, cancellation and overwrite refusal. The host parser checks all truncations and byte positions. The shared
driver tests exercise the binary PMK command and buffer clearing. The separate
physical Zero W test used the installed SD bootfile and a locally enrolled
profile. Both power-up and shell reboot reached DHCP and a successful
gateway ping without keyboard credential entry or a serial sender.
