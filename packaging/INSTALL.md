# Q9 local developer preview

These are test builds. Verify the files with `shasum -a 256 -c SHA256SUMS`.
Use spare media only. Writing an image replaces the entire destination.
Identify the correct device by model and capacity before writing.

* Pi 400 or original Pi Zero W — decompress the matching .img.gz, write
  the .img to a spare SD card using a raw image writer and verify the write.
  Connect HDMI and a keyboard before power on. No Wi-Fi profile, Wi-Fi
  firmware or remote shell credentials are included.
* x86 — use the .img on a spare USB stick. Select legacy BIOS USB boot.
  The live system runs from RAM. Changes disappear at reboot. Ethernet is
  not enabled. There is no installer. Do not format internal disks.
* Classic ESP32 — use a spare 4 MiB board. The full flash binary starts at
  offset 0. Preserve the old flash first. Use a 115200 baud serial console.
* ARM64 virtual or RV64 — extract the .tar.gz in its own directory. With
  QEMU and the DriveWire server already installed, run
  `Q9_SERVER=/absolute/path/to/drivewire-server sh Q9/run.sh`.
  Use an isolated test network. DriveWire may expose the bundled share to
  other machines. Keep private files out of it. Exit with Ctrl-A then X.

At the q9$ prompt try `help`, `mdir`, `mfree` and `procs`.
On a standard desktop try `list /dd/SCRIPTS/wgrid`.
