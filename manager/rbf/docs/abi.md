# RBF: interface to driver, I/O manager and medium

German version: [abi_de.md](abi_de.md)

Basis of `rbf_68k/q9rbf.c` and `rbf_68k/q9rbf_68k_entry.a`. Completes the documents of the
I/O manager in `ioman/docs/`.

## Driver call

Entry: `V_DRIV + word[V_DRIV + M_EXEC + slot]` (slot 0 Init, 2 Read, 4 Write, 6 GetStat,
8 SetStat, 10 Term).

| Register | Read/Write | GetStat/SetStat |
|---|---|---|
| `D0` | sector count (RBF: always 1) | status code |
| `D2` | LSN | – |
| `A1` | path descriptor | path descriptor |
| `A2` | static storage | static storage |
| `A4`, `A5`, `A6` | process, register frame of the caller, system globals | the same |

Data goes through `PD_BUF`, errors through carry and `D1.w`. The device is claimed around every
call through `V_BUSY` (static storage +6); a busy device queues the caller with `Q$IOQu`.

## Path descriptor: fields the driver reads

| Offset | Field | Meaning |
|---|---|---|
| `$0E` | `PD_BUF` | sector buffer |
| `$48` | `PD_DTB` | drive table = static storage + `$36` + drive · 84 |
| `$81` | `PD_DRV` | drive number |
| `$94` | `PD_SSIZE` | word: sector size; the driver sets it on GetStat `SS_VARSECT` (68) |
| `$96` | `PD_CNTL` | word: control bits (bit 0 of the low byte: formatting locked) |

`SS_DSIZE` (64) returns the size of the medium. Without `SS_VARSECT` the sector size is 256.

## Path descriptor: RBF work area

| Offset | Field | Content |
|---|---|---|
| 42 | `PD_SMF` | bit 0: raw access (`/dev@`) |
| 46 | `PD_FDBUF` | second sector buffer, holds the file descriptor |
| 50 | `PD_CP` | byte position |
| 54 | `PD_SIZ` | file size |
| 72 | `PD_DTB` | see above |
| 76 | `PD_BLSN` | LSN in the data buffer (`$FFFFFFFF` = none) |
| 80 | `PD_SHIFT` | byte: log2 of the sector size |
| 82 | `PD_BUFSZ` | word: size of both buffers |
| 84–92 | `PD_MAPLSN`, `PD_MAPSZ`, `PD_CLUS`, `PD_TOT` | allocation map, cluster size, sectors |
| 96, 100 | `PD_LKBEG`, `PD_LKEND` | locked byte range of this path |
| 104, 108 | `PD_FD`, `PD_DFD` | LSN of the file descriptor and of the directory's descriptor |

Option fields that programs see through `SS_OPT`: `PD_ATT` 181, `PD_OFD` 182 (byte address of
the file descriptor = LSN · sector size), `PD_ODFD` 186 (the same for the parent directory),
`PD_DCP` 190 (position of the entry in it; 32 for `.`), `PD_DVT` 194 (device table entry),
`PD_SCTSIZ` 200 (long, sector size), `PD_NAME` 224 (last path component). getwd
implementations such as the one of bash read these fields.

## Process descriptor

Data directory: device at `$148`, LSN of the directory descriptor at `$14E`. Execution
directory: `$158` and `$15E`. The I/O manager sets the device entry, RBF sets the LSN on
`Q$ChgDir`.

## Medium

Identification sector (LSN 0): `DD_TOT` 0 (3 bytes), `DD_MAP` 4, `DD_BIT` 6, `DD_DIR` 8
(3 bytes, root directory), `DD_MAPLSN` 100, `DD_LSNSIZE` 104. File descriptor: `FD_ATT` 0,
`FD_OWN` 1, `FD_DAT` 3, `FD_LNK` 8, `FD_SIZ` 9, `FD_CREAT` 13, segment list from 16 (3 bytes LSN
+ 2 bytes sector count each, ends at count 0). Directory entry 32 bytes: name 28 bytes (last
character with bit 7 set), LSN of the descriptor as long word from 28.

## Assumptions

- Owner check: high byte of `FD_OWN` = group, low byte = user, compared with the low bytes of
  group and user of the process. Group 0 may do everything.
- Size of a drive table 84 bytes (value of the earlier assembly version; does not matter with
  one drive).
