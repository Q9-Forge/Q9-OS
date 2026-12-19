# sc68681 – console driver for SCF (68681 DUART)

Driver for channel A of a 68681 DUART, written in C for QCC with a small assembler entry. The
module name `sc68681` is the name the existing device descriptors expect.

German version: [README_de.md](README_de.md)

## Features

- Input by interrupt into a ring buffer of 16384 bytes in the static storage (16512 bytes in all);
  Read sleeps while the ring is empty and ends on a deadly signal
- Keyboard interrupt and quit characters send their signals to the last process of the device;
  the pause character sets the pause request of the echo device
- XON/XOFF stop and restart the output
- Output by polling the transmitter (bounded wait)
- GetStat `Ready` (bytes waiting), `Opt`, `EOF`; SetStat `SSig` (signal on input), `Relea`,
  `Opt`, `Open`, `Close`; other codes return `QErr$UnkSvc`
- Init programs the interrupt vector and installs the interrupt routine with `Q$IRQ`; Term
  masks the interrupt and removes it

Errors: `QErr$NotRdy`, `QErr$UnkSvc`, and the errors of `Q$IRQ`.

## Files

| File | Content |
|---|---|
| `q9duart.c` | the driver in C |
| `q9duart_68k_entry.a` | module header, entry table, interrupt entry, kernel adapters |
| `build.sh` | build with the QCC chain (module `build/sc68681`, owner 0.0) |

## Build

```sh
export Q9SDK=/path/to/Q9SDK
sh build.sh
```

## Open

- Channel B, baud rate and line settings through SetStat
- Output by interrupt instead of polling
- Emulator test together with the SCF file manager
