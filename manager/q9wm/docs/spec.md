# q9wm: specification

German version: [spec_de.md](spec_de.md)

Behaviour and interfaces of the window file manager `q9wm`. The code of q9wm is written from
this document. Status codes, parameter blocks, error numbers and every offset below belong to
the existing graphics interface of the Q9-System and stay **binary compatible**, so that the
graphics driver and present programs keep working. All values are big-endian (68k). Offsets
are hexadecimal.

## 1. Terms

| Term | Meaning |
| --- | --- |
| device static storage | static storage of the graphics device, shared by driver and q9wm |
| bitmap | one screen window, created by the graphics driver |
| bitmap block | memory of one bitmap; begins with the same terminal part as the device static storage (section 6.2), then the bitmap descriptor |
| console path | `/<dev>`: keyboard input, output to the keyboard terminal |
| bitmap path | `/<dev>/<bitmap>`: input and output through the graphics driver |
| directory path | `/<dev>` opened in directory mode: one entry per bitmap |
| target | the bitmap block of a bitmap path, else the device static storage |
| keyboard device | a character device that `q9kbd` opens and hands over with `QSS_KbdPath`; its keys go to the window with the focus |

## 2. Entry points

q9wm is a file manager with the usual 13 entries; registers as for every manager (`A1` path
descriptor, `A4` process, `A5` caller's register frame, `A6` system globals); errors with carry
set and the code in `D1.w`. Parameters and results are the caller's registers in its frame,
written `cD0`, `cD1`, `cD2`, `cD3`, `cA0`.

| Entry | Behaviour |
| --- | --- |
| Create, Open | section 3 |
| MakDir, ChgDir | `QErr$BPNam` |
| Delete | `QErr$BMode` |
| Seek | no effect, no error |
| Read | bitmap or console path: raw input (4.1); directory path: directory entries (4.3) |
| ReadLn | line input with editing (4.2) |
| Write | raw output (5) |
| WritLn | formatted output (5) |
| GetStat | section 7 |
| SetStat | section 8 |
| Close | section 3.4 |

## 3. Paths

### 3.1 Name rules

- The first element is the device name; `Q$PrsNam` checks it.
- If a `/` follows, the next element is the bitmap name. It may have at most 28 characters
  and must end the path list (followed by CR, space or NUL); otherwise `QErr$BNam`.
- Bitmap names compare without regard to case (ASCII letters).

### 3.2 Opening a bitmap path

1. Search the bitmap table (6.3) for the name; not found: `QErr$BmNotFound`.
2. Fill the path descriptor (6.1): bitmap index, bitmap block, attributes, owner, creation
   date and time, size = (columns × bits per pixel / 8) × rows.
3. Allocate a buffer of 256 bytes (`PD_BUF`).
4. Set the page line counter of the bitmap block to `PD_PAG`.
5. SetStat `QSS_Open` to the driver; `QErr$UnkSvc` is no error.

The access mode is not checked for a bitmap path.

### 3.3 Opening the device

- Directory mode: allocate the buffer, set the directory index to 0, bitmap index to -1,
  bitmap block to 0. The driver is not called.
- Otherwise the mode must contain read or write (else `QErr$BMode`). Bitmap index -1, bitmap
  block 0, buffer as above, page line counter of the device static storage set to `PD_PAG`,
  `QSS_Open` to the driver as in 3.2.

### 3.4 Close

1. If the process no longer holds the path in its path table: SetStat `QSS_Relea` and
   `QSS_Close` to the driver (`QErr$UnkSvc` is no error), then pass the ownership of the target
   and of the echo device (if there is one) on: if the process owns it (`V_LPRC`), the parent
   becomes owner when the path was inherited (`PD_COUNT` > 0) and the parent still holds the
   path; otherwise the owner becomes 0.
2. When no other user is left (`PD_COUNT` = 0), free the buffer.

### 3.5 Claiming the target

Read, ReadLn, Write and WritLn claim the target first, as scf does with its device:

- `V_BUSY` = 0: take it (`V_BUSY` = `V_LPRC` = own process) and copy the special characters of
  the path (pause, interrupt, quit, X-ON, X-OFF) into `V_PCHR`, `V_INTR`, `V_QUIT`, `V_XON`,
  `V_XOFF` of the target, where the keyboard input (section 9) finds them.
- Taken by the own process: nothing to do.
- Taken by another process: release what the own process holds, wait with `Q$IOQu` for that
  process, then start again. A signal received meanwhile ends the call with the signal code
  as error.

At the end of the call `V_BUSY` is released if it holds the own process.

## 4. Input

### 4.1 Read

Raw mode (`PD_RAW` set). Characters come from the driver (Read entry); before each read the page
line counter of the target is reset to `PD_PAG`. If the **first** character is the end of file
character, the result is `QErr$EOF`. Each character is echoed if `PD_EKO` is set. The read ends
after `cD1` characters or after the end of record character (unless that is NUL). `cD1`
returns the count read.

### 4.2 ReadLn

Line mode. The line is built in the path buffer; at most `min(cD1, 256)` characters.

| Character | Action |
| --- | --- |
| NUL | stored without further checks |
| backspace (`PD_BSP`) | remove the last character; echo `PD_BSE`, or `PD_BSE` space `PD_BSE` with `PD_BSO` |
| delete line (`PD_DEL`), interrupt, quit | empty the line: with `PD_DLO` by backspacing, else echo CR |
| end of record (`PD_EOR`) | store, echo, copy the line with this character to the caller; `cD1` = length |
| end of file (`PD_EOF`) | on an empty line `QErr$EOF`, else an ordinary character |
| reprint (`PD_RPR`) | echo CR and type the line again |
| duplicate (`PD_DUP`) | append the rest of the previous line (up to its longest length) |
| pause (`PD_PSC`) | ignored |
| others | upper case with `PD_UPC`; stored and echoed; control characters other than CR echo as `.` |

When the line is full, the overflow character `PD_OVF` is echoed and the character dropped.
The editing behaves as in scf; step 2 of the plan moves it into code shared by both managers.

### 4.3 Directory read

Each Read returns the next used entry of the bitmap table as a 32-byte directory entry:

| Offset | Size | Content |
| --- | --- | --- |
| 0 | 28 | bitmap name, bit 7 set in its last character, rest 0 |
| 28 | 4 | index in the bitmap table (the "file descriptor address" for `QSS_FDInf`) |

`cD1` returns 32. If `cD1` is smaller than 32, only that many bytes are copied. After the
last bitmap: `QErr$EOF`.

## 5. Output

- **Write**: raw (`PD_RAW` set), every byte as it is.
- **WritLn**: with `PD_UPC` lower case becomes upper case; the tab character `PD_Tab` becomes
  spaces up to the next multiple of `PD_Tabs` (one space if `PD_Tabs` = 0); the output ends after
  the end of record character.
- **Line end** (CR, Write and WritLn): if a pause was requested (`V_PAUS` of the target), read
  input up to the pause character (the keyboard input stored it) and then wait for a key. With
  `PD_PAU` the page line counter counts down; at 0 wait for a key. In both cases pause
  characters are skipped and the key that ends the wait is consumed. Then CR, column 0, and in
  line mode LF (with `PD_ALF`) and `PD_NUL` nulls.
- Every other character counts one column (`PD_Col`). An echo of CR does not pause.
- **Bitmap path**: characters go to the driver (Write entry); `V_WAKE` of the target is cleared
  before every driver call.
- **Console path**: characters go to the keyboard device with `Q$Write` on its system path
  (8.2). While X-OFF is set (6.2) the writer sleeps with `V_WAKE` of the device static storage =
  its process; X-ON wakes it. Without a keyboard device the output is dropped.
- `cD1` returns the count written; on an error the count so far and the error.

## 6. Data layouts

### 6.1 Path descriptor, q9wm part

The fields from `$2A` on are those of scf (echo device, previous line length, raw mode); options
from `$80` as in scf. q9wm adds:

| Offset | Size | Content |
| --- | --- | --- |
| `$44` | 2 | bitmap index, -1 = none |
| `$46` | 4 | bitmap block, 0 = none. **Read by the graphics driver** to find the bitmap of a path |
| `$4A` | 2 | directory path: next index |
| `$4C` | 2 | attributes of the bitmap |
| `$4E` | 2 | owner |
| `$50` | 6 | creation date and time: yy mm dd hh mm ss |
| `$56` | 4 | size of the bitmap in bytes |

### 6.2 Terminal part (device static storage and every bitmap block)

| Offset | Size | Content | Written by |
| --- | --- | --- | --- |
| `$04` | 2 | `V_LPRC` owner; receives the keyboard signals | q9wm |
| `$06` | 2 | `V_BUSY` process using it, 0 = free | q9wm |
| `$08` | 2 | `V_WAKE` process to wake on input | q9wm, driver |
| `$33` | 1 | `V_LINE` lines until the page pause | q9wm |
| `$34` | 1 | `V_PAUS` pause requested | keyboard input, q9wm |
| `$35`–`$37` | 3 | `V_INTR`, `V_QUIT`, `V_PCHR` | q9wm |
| `$39`, `$3A` | 2 | `V_XON`, `V_XOFF` | q9wm |
| `$54` | 2 | characters in the input buffer | keyboard input, driver |
| `$56` | 4 | next character out of the input buffer | driver |
| `$5A` | 4 | next free place in the input buffer | keyboard input |
| `$5E` | 256 | input ring buffer | keyboard input |
| `$15E` | 2 | process to signal on input (`QSS_SSig`), 0 = none | driver, keyboard input |
| `$160` | 2 | its signal code | driver |
| `$16A` | 1 | X-OFF received (`$16A`–`$16B` is tested as a word) | keyboard input |
| `$16C` | 2 | second waiting process; set by the driver, cleared with `V_WAKE` | driver, keyboard input |

The graphics driver reads the input buffer in its Read entry and sleeps there until input
arrives. When a caller reads or registers on the auxiliary buffer (6.4), q9wm masks the
interrupts of the device with the SR value at `$282` of the device static storage.

### 6.3 Device static storage, further fields

| Offset | Size | Content |
| --- | --- | --- |
| `$176` | 4 | keyboard reader: descriptor of the process that handed over the keyboard path (`QSS_KbdPath`), 0 = none |
| `$17A` | 84 | not used by q9wm (kept free) |
| `$1CE` | 2 | system path number of the keyboard device, -1 = none |
| `$1D0` | 4 | not used by q9wm (kept free) |
| `$1D4` | 2 | focus switch character (low byte) |
| `$1EC` | 2 | display shut-off counter; the driver counts it down, 0 = display off |
| `$1EE` | 2 | display shut-off time (reload value), 0 = never |
| `$20E` | 4 | bitmap block of the window with the focus; set by the driver |
| `$212` | 1 | focus mode: negative = fixed (switch character inactive) |
| `$213` | 1 | focus on: non-zero = keys go to `$20E`, 0 = keys go to the console |
| `$214` | 4 | offset of the function key pointer in a bitmap block (`$198`), for the keyboard driver |
| `$282` | 2 | SR value that masks the interrupts of the device |
| `$38E` | 128 | bitmap table: 32 pointers to bitmap blocks, 0 = free |
| `$7F4C` | 4 | default function key table of the keyboard driver; the graphics driver copies it into every new bitmap |
| `$7F50`–`$7FA7` | | auxiliary keyboard, 6.4 |

The driver initialises these fields in its Init: input buffer empty with both pointers at
`$5E`, `$15E` = 0, X-OFF clear, keyboard path `$1CE` = -1, focus `$20E` = 0, focus mode 0,
bitmap table empty, auxiliary pointers at `$7F5C` with the end at `$7F9C`, `$7FA4` = -1. A new
bitmap block gets the same terminal part from the driver.

### 6.4 Auxiliary keyboard

| Offset | Size | Content |
| --- | --- | --- |
| `$7F50` | 4 | next character out |
| `$7F54` | 4 | next free place |
| `$7F58` | 4 | end of the buffer |
| `$7F5C` | 64 | ring buffer |
| `$7F9C` | 2 | characters in the buffer |
| `$7F9E` | 2 | non-zero: auxiliary mode, all keys go here |
| `$7FA0` | 2 | process to signal, 0 = none |
| `$7FA2` | 2 | its signal code |
| `$7FA4` | 2 | character put back, -1 = none (q9wm handles it at once, 7) |
| `$7FA6` | 2 | not used by q9wm |

### 6.5 Bitmap block

Terminal part as in 6.2, then:

| Offset | Size | Content |
| --- | --- | --- |
| `$198` | 4 | function key table of the bitmap (`$600` bytes, from the driver) |
| `$19C` | | bitmap descriptor of the graphics interface |

Fields of the bitmap descriptor that q9wm uses (offsets relative to it):

| Offset | Size | Content |
| --- | --- | --- |
| `$06` | 2 | columns (pixels) |
| `$08` | 2 | rows (pixels) |
| `$0A` | 2 | bits per pixel |
| `$74` | 32 | name, NUL-terminated |
| `$98` | 2 | attributes |
| `$9A` | 2 | owner |
| `$9C` | 6 | creation date and time: yy mm dd hh mm ss |

### 6.6 Parameter block of `QSS_CrBm`

| Offset | Size | Content |
| --- | --- | --- |
| 0 | 2 | columns |
| 2 | 2 | rows |
| 4 | 2 | bits per pixel |
| 6 | 4 | pointer to the name |

## 7. GetStat

| Code | Name | Behaviour |
| --- | --- | --- |
| `$00` | `QSS_Opt` | nothing (the I/O manager copies the options) |
| `$0F` | `QSS_FD` | file descriptor of the path's bitmap (7.1) to `cA0`, `cD2` bytes (≤ 0: nothing, > 256: `QErr$BMode`) |
| `$20` | `QSS_FDInf` | 16 bytes file descriptor of the bitmap with index `cD3` to `cA0`; free entry: `QErr$BmNotFound` |
| `$220` | `QSS_AuxKbd` | `cD2` ≠ 0: auxiliary mode on; clears a pending auxiliary signal |
| `$221` | `QSS_AuxRead` | next character of the auxiliary buffer to `cD0`; when empty, sleep until a character arrives |
| `$222` | `QSS_AuxRdy` | `cD0` = characters waiting; 0: `QErr$NotRdy` |
| `$223` | `QSS_AuxSSig` | send signal `cD2` when auxiliary data is ready (at once if there is some); once |
| `$224` | `QSS_AuxPut` | put character `cD2` (low byte) back: q9wm handles it at once in the caller's context like a key, from step 4 of section 9 (switch character, focus, special characters) |
| others | | to the driver (GetStat entry) |

### 7.1 File descriptor

16 bytes: attributes (low byte), owner (2), date yy mm dd hh mm (5), link count (1), size (4),
creation date yy mm dd (3). q9wm always sets the link count to 1.

## 8. SetStat

On a bitmap path the calling process first becomes owner of the bitmap (`V_LPRC` of the block).

| Code | Name | Behaviour |
| --- | --- | --- |
| `$00` | `QSS_Opt` | copy 28 bytes from `cA0` into the options, the special characters into the target (as in 3.5), then to the driver; `QErr$UnkSvc` is no error |
| `$100` | `QSS_CrBm` | create a bitmap (8.1) |
| `$10A` | `QSS_SetKey` | detach the keyboard device; a device name gives `QErr$UnkSvc` (8.2) |
| `$226` | `QSS_KbdPath` | new, q9wm only: take the keyboard path of the caller (8.2) |
| `$227` | `QSS_KeyIn` | new, q9wm only: one key from the keyboard reader (section 10) |
| others | | to the driver (SetStat entry); this includes the window, font, plot and driver codes `$101`–`$109`, `$10B`–`$13F`, `$140`– |

### 8.1 `QSS_CrBm`

- `cA0` → parameter block (6.6), `cD2` = attributes.
- Name longer than 28 characters: `QErr$BNam`; a bitmap of that name exists: `QErr$BmExists`.
- The driver creates the bitmap (SetStat `$100`) and returns its block in `cA0`; q9wm restores
  the caller's `cA0` afterwards.
- q9wm then writes into the descriptor: attributes = `cD2`, owner = low byte of the group and
  low byte of the user of the path, creation date and time from `Q$Time` (Gregorian, year
  modulo 100).

### 8.2 `QSS_SetKey` and `QSS_KbdPath`

q9wm opens no device inside a manager call: a nested `Q$Open` overruns the system stack of the
calling process. The keyboard reader `q9kbd` (section 10) opens the keyboard device in user
state and hands its path over. q9wm then uses the device only through that system path and
public I/O calls; it does not call its driver directly.

`QSS_SetKey`: with `cA0` = 0 detach the keyboard device. With a device name in `cA0` (the
older form) q9wm answers `QErr$UnkSvc`. Detaching marks it detached (`$1CE` = -1), clears the
reader (`$176`), closes the path of q9wm and sends `QS$Abort` to a running reader unless the
reader is the caller; the reader ends.

`QSS_KbdPath`: `cA0` = path number of the keyboard device in the caller's path table, `cD2` =
switch character (low byte), `cD3` = focus mode (< 0 fixed on, 0 off, > 0 on); `$212`/`$213`
become `$FFFF`, `$0000` or `$00FF`.

1. The caller has opened the device in update mode and set its path options (`QSS_Opt`): echo,
   upper case, auto line feed, nulls, page pause and the pause, interrupt, quit, X-ON and X-OFF
   characters are 0, so that every key arrives unchanged and section 9 alone acts on them.
2. A path number of 32 or more or an unused entry: `QErr$BPNum`. A reader that runs and still
   holds the keyboard path (`Q$GProcP`, path table): `QErr$DevBsy`. An attached device of a
   reader that ended is detached first, without a signal.
3. q9wm takes the system path number from the path table (`P$Path`) and adds itself as a user
   with `Q$Dup` in system state; so the path stays open for the console output (section 5)
   when the reader ends. It is stored at `$1CE`, the caller at `$176`.
4. Keyboard link: SetStat 1234 on the keyboard path, `D2` = address of `$20E`. If the driver
   knows it, it returns its default function key table in `D0`: store it at `$7F4C` and
   `$198` at `$214`. A driver without it is no error.

## 9. Keyboard input

For every key the keyboard reader does, in this order:

1. (A character put back with `QSS_AuxPut` starts at step 4, see section 7.)
2. Display: if the shut-off counter is 0 (display off) and the shut-off time is not 0, the
   display goes on again; in focus mode (`$213` ≠ 0) this key is dropped. In any case the
   counter is reloaded with the shut-off time.
3. Auxiliary mode: the key goes into the auxiliary buffer (dropped when full); a registered
   process gets its signal once.
4. Switch character (not in fixed mode): toggles `$213`, the key is dropped.
5. Target: with focus on the bitmap block at `$20E` (none: drop the key), else the device
   static storage (console).
6. Special characters of the target (6.2), unless the key is NUL:
   - interrupt / quit: signal `QS$Intrpt` / `QS$Abort` to `V_LPRC` of the target (if set), then
     store the key;
   - pause: set `V_PAUS`, store the key;
   - X-ON: clear X-OFF, wake `V_WAKE`; not stored;
   - X-OFF: set X-OFF; not stored.
7. Store in the input buffer (dropped when 256 characters wait). A process registered with
   `QSS_SSig` gets its signal once; the process in `V_WAKE` gets `QS$Wake`, and `V_WAKE` and
   `$16C` are cleared.

Because of the path options of 8.2 the driver of the keyboard device passes every character on.

## 10. Keyboard reader

Some process has to wait for keys and run section 9 even while no program reads. A manager
must not build such a process by hand (descriptor from `Q$AllPrc`, own register frame, then
`Q$AProc`): the frame and the descriptor fields are internals of the kernel. In the Q9 kernel
the saved frame holds d0–d7/a0–a6 (60 bytes) followed by SR and PC, `Q$AProc` expects a stack
and frame made by `Q$Fork`, and the descriptor area from `$2C0` belongs to the debugger.

Decision: the small program **`q9kbd`** reads the keyboard in user state and passes the keys
to q9wm.

1. `q9kbd` opens the console path `/<dev>` and the keyboard device, sets the path options of
   8.2 and hands the keyboard path over with `QSS_KbdPath` (arguments: path number, switch
   character, focus mode).
2. It reads only when `QSS_Ready` says a key waits; otherwise it asks for a signal with
   `QSS_SSig` and sleeps (at most a quarter of a second, against a lost signal). A waiting
   `Q$Read` would hold the device and block the output of every other process on it.
3. Each key goes to q9wm with SetStat `QSS_KeyIn` on the console path (`cD2` = key); q9wm runs
   section 9 in the context of `q9kbd`, which needs no nested I/O call.
4. Only one reader at a time (8.2). `QSS_KeyIn` from another process, or after detaching,
   returns `QErr$EOF`; `q9kbd` then ends. `QSS_SetKey` 0 sends it `QS$Abort`.
5. The startup file starts `q9kbd` in the background. Its options are fixed in its own manual
   page.

This needs only public services and works the same on 68k, x86 and ESP32. Other ways were
considered: the reading process fetches keys itself (interrupt and quit would not arrive while
a program only writes), the keyboard driver delivers keys into q9wm (new driver interface;
possible later with the compositor), a new kernel service for system processes (kernel change), and q9wm opening and reading the
device inside `QSS_SetKey`/`QSS_KbdRun` (the first version: the nested `Q$Open` overran the
system stack of the caller).

## 11. Driver interface

Entry as with scf: driver module + word at (driver module + `QM$Exec` + slot), slots 2 Read,
4 Write, 6 GetStat, 8 SetStat. Registers: `D0` character or status code, `A1` path descriptor,
`A2` **device** static storage (also on a bitmap path; the driver finds the bitmap through
`$46` of the path descriptor), `A4`–`A6` as at the manager entry. Status codes go to the driver
in `D0` and in `cD1` of the caller's frame; q9wm saves and restores `cD1` when it calls the driver with a
code of its own (`QSS_Open`, `QSS_Close`, `QSS_Relea`).

All accesses to the device static storage (6.2–6.4) sit in one C module of q9wm, so that the
layout can be replaced by a new driver interface later (README, "Compatibility").

## 12. Error codes

| Code | Name | Meaning |
| --- | --- | --- |
| `$4100` | `QErr$BmExists` | a bitmap of that name exists |
| `$4101` | `QErr$BmBusy` | bitmap is in use |
| `$4102` | `QErr$BmNotFound` | bitmap not found |

Besides those: `QErr$BMode`, `QErr$BPNam`, `QErr$BNam`, `QErr$DevBsy`, `QErr$EOF`, `QErr$NotRdy`,
`QErr$UnkSvc` and the errors of the driver (`$4000`–`$4012`).

## 13. Decisions where the interface leaves room

- The link count in a file descriptor is always 1 (7.1).
- A directory read copies at most `cD1` bytes (4.3).
- Keyboard reader `q9kbd` in user state with `QSS_KbdPath` and `QSS_KeyIn` (8.2, section 10);
  q9wm opens no device itself.

## 14. Tests for step 1

Test driver with bitmaps in RAM (no display): creates bitmap blocks for `QSS_CrBm`, keeps the
bitmap table, serves its Read entry from the input buffer and logs its Write entry. In the emulator:

1. `QSS_CrBm` twice with the same name (`QErr$BmExists`), names of 28 and 29 characters.
2. Open `/<dev>/<bitmap>` in any case, unknown name, name followed by a further element.
3. Directory listing; `QSS_FD`, `QSS_FDInf` with used and free index.
4. Write/WritLn with tabs, upper case, page pause; Read/ReadLn with every editing character.
5. Keyboard: start `q9kbd` with a terminal as keyboard device, focus switch, interrupt to the
   owner, X-ON/X-OFF on the console path, auxiliary mode with all five codes; `QSS_SetKey`
   with a name (`QErr$UnkSvc`), a second `QSS_KbdPath` (`QErr$DevBsy`), detaching while
   `q9kbd` runs.
6. Two processes on the same bitmap (claiming, `Q$IOQu`), close with inherited paths.
