# SCF: interface to driver and I/O manager

German version: [abi_de.md](abi_de.md)

Basis of `scf_68k/q9scf.c` and `scf_68k/q9scf_68k_entry.a`. The offsets belong to the Q9
interface and stay binary compatible.

## Driver call

Entry: driver module + word[driver module + `M_EXEC` + slot] (slot 2 Read, 4 Write, 6 GetStat,
8 SetStat). Registers: `D0` character or status code, `A1` path descriptor, `A2` static
storage, `A4` process, `A5` register frame of the caller, `A6` system globals. Read returns the
character in `D0.b`; errors through carry and `D1.w`. `V_WAKE` is cleared before every call.
Read blocks in the driver.

## Static storage (SCF part)

| Offset | Field | Meaning |
|---|---|---|
| 4 | V_LPRC | last process; target of keyboard signals |
| 6 | V_BUSY | process using the device (0 = free) |
| 8 | V_WAKE | process the driver wakes |
| 10 | V_PATHS | list of open paths |
| 46 | V_DEV2 | static storage of the echo device |
| 50 | V_TYPE | parity and format from `PD_PAR` |
| 51 | V_LINE | lines until the page pause |
| 52 | V_PAUS | the driver saw the pause character |
| 53/54/55 | V_INTR, V_QUIT, V_PCHR | interrupt, abort, pause character |
| 57/58 | V_XON, V_XOFF | flow control |
| 70 | V_HANGUP | line lost; every path then returns `QErr$HangUp` |

SCF writes the characters here from the path options when it claims the device.

## Path descriptor (SCF part)

`PD_DV2` (42): device table entry of the echo device, attached with `Q$Attach` to the name at
descriptor + `PD_D2P`. **All output goes through this device**; without an echo device there
is no output. `PD_BUF` (14): line buffer of 256 bytes. Own fields: 46 length of the previous
line, 48 raw mode, 50 line lost.

Options from 128: UPC 1, BSO 2, DLO 3, EKO 4, ALF 5, NUL 6, PAU 7, PAG 8, BSP 9, DEL 10, EOR 11,
EOF 12, RPR 13, DUP 14, PSC 15, INT 16, QUT 17, BSE 18, OVF 19, PAR/BAU 20 (word), D2P 22
(word), XON 24, XOFF 25, TAB 26, TABS 27, TBL 28 (device table entry); column at 32 (word).
Writing `SS_Opt` takes the first 28 bytes.

## Sequences

- **Open:** only a device name is allowed (`Q$PrsNam`), no directory mode; allocate the
  buffer; attach the echo device; take the line setting from the next path of the device;
  driver SetStat 42 (unknown = fine).
- **Close:** called on every close. If the process no longer holds the path: SetStat 27, pass
  `V_LPRC` to the parent if it still has the path. At `PD_COUNT` 0: SetStat 43, detach the
  echo device, free the buffer.
- **Claiming the device:** before Read, Write and SetStat set `V_BUSY` of both devices to the
  own process; if one is taken, release everything and wait for the owner with `Q$IOQu`. A
  signal below 32 ends the wait.
- **Line end on output:** CR honours a pause (`V_PAUS`) and the page pause, resets the column
  and in formatted mode appends LF (`PD_ALF`) and `PD_NUL` nulls.

## Compiler notes (QCC)

- Parenthesised assignment targets (`(*p) = 0`) are rejected; `*p = 0` works.
- `extern` prototypes select another calling convention with a non-re-entrant scratch area in
  the code; prototypes without `extern` use the own stack convention.
- The front end reports errors only as `FAIL`, without a line.
- Module size: 12.7 KB in C against 2.3 KB of the former assembly version.
