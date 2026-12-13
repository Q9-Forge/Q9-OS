# Q9 sound

The Pi 400 SD build includes a write-only `/snd` device and the `play` command.
Use an audio-capable display or receiver on HDMI0. The firmware must already
have enabled HDMI packet mode. Run `play` for four ascending notes, or
`play /dd/music/song.wav` for a signed 16-bit little-endian PCM WAV file.
To create the example on a fresh card, run `makdir /dd/music` followed by
`play -w /dd/music/song.wav`. This writes a 4.8-second sample and refuses
to overwrite an existing file. Use `play &` to run it alongside another application.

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

The following scalar status codes are in `kernel/kernel_common/native/sound.h`.
Pass the code in x1 and the set value in x2. I$GetStt returns the value in x0.

| Code | Access | Meaning |
| --- | --- | --- |
| Q9A_SS_SND_FORMAT | Get, Set | Q9A_SND_FORMAT(hz, channels), 8000–48000 Hz, 1 or 2 channels. Set only with an empty queue. |
| Q9A_SS_SND_VOLUME | Get, Set | Stream gain, 0–100 percent |
| Q9A_SS_SND_SPACE | Get | Available source bytes |
| Q9A_SS_SND_PENDING | Get | Source bytes waiting to be mixed |
| Q9A_SS_SND_CLEAR | Set | Drop unmixed samples and reset resampling phase |

Pending and clear refer to the stream queue. Already mixed output can
remain in the hardware queue for about 60 ms.

## Modules

IOMan resolves the kind 3 sound descriptor on first open. The `sndfm`
file manager connects `sndmix` and the selected driver. The mixer handles
32 independent 4096-frame queues, integer rate conversion by sample repetition,
gain and saturating addition. It outputs 480 stereo frames per block.
The scheduler polls the manager through the existing IOMan poll callback.

The `sndpi` driver owns BCM2711 HDMI0 registers, IEC 60958 framing and
the DMA ring in the reserved uncached Pi shared block. It uses an available
firmware-reported DMA channel in 7–10. A stalled channel stops playback.
No application owns DMA memory or needs hardware addresses.

Set `Q9A_SOUND_DRIVER=sndnull` when building to select the test sink.
It accepts blocks without real-time pacing. No USB audio driver is provided.

## Verification

From kernel/kernel_arm64 run

```sh
Q9A_BOARD=pi400 Q9A_BOOT_SOURCE=sd sh build.sh "$PWD/build/pi400-sound"
cc -std=c11 -I. -Wall -Wextra -Werror -fsanitize=address,undefined tests/sound/sound_test.c -o build/sound-test
build/sound-test
python3 tests/io/bindings_test.py build/pi400-sound
```

Hardware references include the [BCM2711 device tree](https://github.com/raspberrypi/linux/blob/rpi-6.6.y/arch/arm/boot/dts/broadcom/bcm2711.dtsi),
[VC4 HDMI register definitions](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/vc4/vc4_hdmi_regs.h)
and [Circle's HDMI sound driver](https://github.com/rsta2/circle/blob/master/lib/sound/hdmisoundbasedevice.cpp).
