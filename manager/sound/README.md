# Q9 sound

The Pi 400 SD build and the PC distribution include a write-only `/snd` device and the `play` command.
On the Pi, use an audio-capable display or receiver on HDMI0. The firmware must already
have enabled HDMI packet mode. Run `play` for four ascending notes, or
`play /dd/music/song.wav` for a signed 16-bit little-endian PCM WAV file.
To create the example on a fresh card, run `makdir /dd/music` followed by
`play -w /dd/music/song.wav`. This writes a 4.8-second sample and refuses
to overwrite an existing file. Use `play &` to run it alongside another application.

## Master volume

Run `volume` to read the level or `volume 25` to set it. The default is
25% after reboot. Values range from 0 (mute) through 100 (unity).
The mixer applies this gain to the sum of all streams before clipping.
Changing it affects the next mixed block and preserves stream and window
levels. Queued hardware audio may take a few milliseconds to drain.
The service-block binding retains the setting in the named Q9 event
`sndmaster` across the last device detach. The native binding retains
the mixer instance.

## Output selection

Run `play -l` to list the output types exposed by the driver. The active
route and detected connections are marked separately. An unmarked jack
may lack presence detection. A speaker entry describes a firmware-configured
output. It cannot confirm that a physical speaker is installed. Run `play -o hdmi` for the test melody or
`play -o lineout /dd/music/song.wav` to route a WAV file. Other options are
`phones`, `speaker` and `auto`. The Pi driver supports HDMI only.

Applications can open a named playback endpoint directly through the one
`snd` descriptor.

| Path | Output |
| --- | --- |
| `/snd` | Default playback, including the existing GetStat and SetStat interface |
| `/snd/out/hdmi` | HDMI |
| `/snd/out/headphones` | Headphone jack |
| `/snd/out/internal_speaker` | Built-in speaker |
| `/snd/out/line_out` | Line output |

IOMan passes the pathname to the shared `sndfm` file manager, which
resolves the endpoint on open. A named endpoint that is unavailable
returns error 246 without falling back to the default. The current
drivers provide playback. Opens under `/snd/in` return error 246.

Each open has a private stream. Concurrent opens of the same endpoint
mix through one physical route. A request for a different route returns
error 250 while another route has open streams or queued audio. Once a
borrowed route drains, the next default open restores the previous
output. An open named stream keeps its route for its lifetime.

On the PC a route selected through the legacy SetStat interface lasts
until the last detach. Use `iniz -k snd` before selecting a route to
retain it for games and `deiniz snd` to release that reference.

## Path contract

Streams opened by a program inherit its terminal group. The title bar
adjusts group gain independently of a program’s stream volume. Muting
still drains queued frames so playback timing is preserved.

Open `/snd` in mode 2. Each open gets an independent stream. Duplicated and
inherited paths share that stream. Write whole frames using I$Write in
blocks up to 4096 bytes. The default is 48000 Hz stereo at 100 percent.
Each channel occupies two bytes, left first. A full queue returns -246
without consuming bytes. Sleep for a tick (F$Sleep argument 2) before retrying.
Close releases the path and lets buffered data play out.

The following scalar status codes are in `include/q9sound.h`.
Pass the code in x1 and the set value in x2. I$GetStt returns the value in x0.

| Code | Access | Meaning |
| --- | --- | --- |
| Q9A_SS_SND_OUTPUTS | Get | Mask of output types discovered by the driver |
| Q9A_SS_SND_CONNECTED | Get | Mask of outputs with a detected connection |
| Q9A_SS_SND_OUTPUT | Get, Set | Active output bit. Set zero for automatic selection on a default stream |
| Q9A_SS_SND_FORMAT | Get, Set | Q9A_SND_FORMAT(hz, channels), 8000–48000 Hz, 1 or 2 channels. Set only with an empty queue. |
| Q9A_SS_SND_MASTER | Get, Set | Master gain, 0–100 percent, shared by all streams |
| Q9A_SS_SND_VOLUME | Get, Set | Stream gain, 0–100 percent |
| Q9A_SS_SND_SPACE | Get | Available source bytes |
| Q9A_SS_SND_PENDING | Get | Source bytes waiting to be mixed |
| Q9A_SS_SND_CLEAR | Set | Drop unmixed samples and reset resampling phase |

Output bits are `Q9A_SND_HDMI` (1), `Q9A_SND_PHONES` (2),
`Q9A_SND_SPEAKER` (4) and `Q9A_SND_LINEOUT` (8). Multiple physical
jacks of the same kind share a bit.

Pending and clear refer to the stream queue. Already mixed output can
remain in the hardware queue for about 60 ms.

## Modules

IOMan resolves the sound descriptor on first open. The `sndfm`
file manager connects `sndmix` and the selected driver. The mixer handles
32 independent 4096-frame queues, integer rate conversion by sample repetition,
gain and saturating addition. It outputs 480 stereo frames per block.
The native scheduler polls the manager through the IOMan poll callback.
The PC service binding registers a tick callback through Q$Irq.
The `sndhda` driver owns the controller command rings, codec connections,
pin routing and playback DMA. PCI access lives in `driver/sound/pc_x86`.
The [PC image guide](../../tools/image/x86/README.md#sound) covers the
hardware requirements and QEMU recording test.

The `sndpi` driver owns BCM2711 HDMI0 registers, IEC 60958 framing and
the DMA ring in the reserved uncached Pi shared block. It uses an available
firmware-reported DMA channel in 7–10. A stalled channel stops playback.
No application owns DMA memory or needs hardware addresses.

Set `Q9A_SOUND_DRIVER=sndnull` when building to select the test sink.
It accepts blocks without real-time pacing. No USB audio driver is provided.

## Verification

From kernel/ports/arm64 run

```sh
Q9A_BOARD=pi400 Q9A_BOOT_SOURCE=sd sh build.sh "$PWD/build/pi400-sound"
cc -std=c11 -I. -Wall -Wextra -Werror -fsanitize=address,undefined tests/sound/sound_test.c -o build/sound-test
build/sound-test
python3 tests/io/bindings_test.py build/pi400-sound
```

Hardware references include the [BCM2711 device tree](https://github.com/raspberrypi/linux/blob/rpi-6.6.y/arch/arm/boot/dts/broadcom/bcm2711.dtsi),
[VC4 HDMI register definitions](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/vc4/vc4_hdmi_regs.h)
and [Circle's HDMI sound driver](https://github.com/rsta2/circle/blob/master/lib/sound/hdmisoundbasedevice.cpp).

For HD Audio see the [controller register definitions](https://github.com/torvalds/linux/blob/master/include/sound/hda_register.h),
[codec verbs](https://github.com/torvalds/linux/blob/master/include/sound/hda_verbs.h)
and the [ALC269VB initialization reference](https://github.com/torvalds/linux/blob/v6.8/sound/pci/hda/patch_realtek.c#L10629-L10665).
