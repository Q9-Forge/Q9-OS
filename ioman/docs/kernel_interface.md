# Kernel interface of the 68k I/O manager

German version: [kernel_interface_de.md](kernel_interface_de.md)

How the 68k kernel and the I/O manager module `ioman` work together. Callcodes, registers
and layouts are part of the Q9 binary interface: existing 68k programs depend on them.

## Start

The kernel links the module `ioman` (type system module, re-entrant, system state) and
calls its execution entry once during start-up. The entry

1. initializes the manager (path table, backend registry, device table), and
2. installs its service entries with `Q$SSvc`.

On failure it returns with carry set and the error number in `D1.w`. `A4` and `A6` are
preserved.

The `Q$SSvc` table has one line per service: the service number (word), then the offset of
the entry relative to that word plus four (word). `$FFFF` ends the table.

| Service | Callcode | Kind |
|---|---:|---|
| `Q$Attach` | `$80` | device |
| `Q$Detach` | `$81` | device |
| `Q$Create` | `$83` | name |
| `Q$Open` | `$84` | name |
| `Q$Seek` | `$88` | path |
| `Q$Read` | `$89` | path |
| `Q$Write` | `$8A` | path |
| `Q$ReadLn` | `$8B` | path |
| `Q$WritLn` | `$8C` | path |
| `Q$GetStt` | `$8D` | path |
| `Q$SetStt` | `$8E` | path |
| `Q$Close` | `$8F` | path |

`Q$MakDir` (`$85`), `Q$ChgDir` (`$86`), `Q$Delete` (`$87`) and `Q$Dup` (`$82`) are still
handled by the kernel (see [status.md](status.md)).

## Register frame

Every service entry is called with `A5` pointing to the caller's register frame (72 bytes).
The manager reads its arguments from the frame and writes its results back into it; the
kernel restores the caller's registers from the frame.

| Offset | Register | Offset | Register |
|---:|---|---:|---|
| `$00` | D0 | `$20` | A0 |
| `$04` | D1 | `$24` | A1 |
| `$08` | D2 | `$28` | A2 |
| `$0C` | D3 | `$2C` | A3 |
| `$10` | D4 | `$30` | A4 |
| `$14` | D5 | `$34` | A5 |
| `$18` | D6 | `$3C` | A7 |
| `$1C` | D7 | `$40` | SR (word), `$42` PC (long), `$46` format (word) |

Errors: carry set, error number in `D1.w`. Success: carry clear.

## Registers per service

| Service | In | Out |
|---|---|---|
| `Q$Create`, `Q$Open` | `D0.b` access mode, `A0` path name | `D0.w` path number, `A0` behind the name |
| `Q$Read`, `Q$Write` | `D0.w` path, `D1.l` byte count, `A0` buffer | `D1.l` bytes transferred |
| `Q$ReadLn`, `Q$WritLn` | `D0.w` path, `D1.l` buffer size or length, `A0` buffer | `D1.l` bytes transferred (with the CR) |
| `Q$Seek` | `D0.w` path, `D1.l` position | none |
| `Q$GetStt`, `Q$SetStt` | `D0.w` path, `D1.w` status code, further registers per code | per code |
| `Q$Close` | `D0.w` path | none |
| `Q$Attach` | `D0.b` access mode, `A0` device name | `A2` device table entry |
| `Q$Detach` | `A2` device table entry | none |

The access mode carries read (bit 0) and write (bit 1). Mode 0 counts as read and write.
On backend paths the manager rejects `Q$Read`/`Q$ReadLn` without read access and
`Q$Write`/`Q$WritLn` without write access (error `$CB`). On file manager paths the file
manager checks the mode itself.

Path names are scanned up to 256 bytes. The manager does not copy data: buffer addresses go
to the backend or file manager unchanged. Zero addresses and ranges that wrap around the
32-bit address space are rejected; mapping and access rights are not checked.

## Path numbers

A program sees **process path numbers** 0–31, the index into the path table of its process
descriptor (`$168`, 32 words). The manager has its own **system path numbers**:

| System paths | Served by |
|---|---|
| 1–32 | the CPU-neutral manager core (backends such as `/q9t`) |
| 33–62 | file manager modules (SCF, RBF, …) through the device layer |

- **Open/Create:** after a successful call the manager stores its system path number in the
  first free word of the process path table. The caller gets that word's index in `D0.w`.
  If no word is free, the new path is closed again and the call fails with `$C8`.
- The kernel marks a word that belongs to the manager with **bit 15**. It routes all path
  services on such a word to the manager.
- **Path services:** the entry translates the process number in `D0.w` of the frame to the
  system number (word without bit 15), calls the C dispatcher and restores the caller's
  number afterwards. An empty word or a number of 32 and above gives `$C9`.
- **Close:** a successful close clears the process path table word.
- **Process exit:** the kernel closes every marked path of the process through `Q$Close`.

## Calling C from assembler

- The C code is called PC-relative (`bsr`). An absolute `jsr` would jump to the unrelocated
  offset inside the module.
- QCC pushes arguments in parameter order. For `f(callcode, frame)` the assembler pushes
  `callcode` first, then `frame`; inside the function the last parameter is at `8(a5)`.
- `D2`–`D7` survive a C call, `A1` does not.
- Branches between the files of the module are 16 bits wide. The link order in the
  `Makefile` keeps all targets in range.

## Error numbers

| Number | Name | Meaning |
|---:|---|---|
| `$C8` | `Q9_ERR_PTHFUL` | path table full |
| `$C9` | `Q9_ERR_BPNUM` | bad path number |
| `$CB` | `Q9_ERR_BMODE` | access mode not allowed |
| `$CC` | `Q9_ERR_DEVOVF` | device table full |
| `$CD` | `Q9_ERR_BMID` | bad module (sync, type or layout) |
| `$CF` | `Q9_ERR_MEMFUL` | no memory |
| `$D0` | `Q9_ERR_UNKSVC` | unknown or unsupported service |
| `$DD` | `Q9_ERR_MNF` | module or device not found |
| `$E1` | `Q9_ERR_PARAM` | bad parameter |
| `$FA` | `Q9_ERR_DEVBSY` | device busy |

Errors of a backend, a file manager or a driver are passed on unchanged.
