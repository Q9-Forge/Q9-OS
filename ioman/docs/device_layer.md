# Device layer of the 68k I/O manager

German version: [device_layer_de.md](device_layer_de.md)

A name that no backend of the manager core claims goes to the device with the same name:
`/term` → device `term`, `/dd/SYS/motd` → device `dd` with the rest `SYS/motd`. The device
layer binds the device's modules, keeps the device table and runs paths through the
device's file manager. Sources: `ioman_68k/q9ioman_68k_module.c`, `_bind.c`, `_devtab.c`,
`_pathdesc.c`.

## Modules

All values are big endian. Every module starts with the sync word `$4AFC`, the module size
at `$04`, the name offset at `$0C` and type/language at `$12`. The manager checks every
offset it uses against the module size; a module that fails gets `$CD`.

| Module | Type | Fields used |
|---|---:|---|
| Device descriptor | `$0F` | `$30` port, `$34` vector, `$35` IRQ level, `$36` IRQ priority, `$37` device mode, `$38` file manager name offset, `$3A` driver name offset, `$3C` configuration offset, `$46` size of the initialization table, which starts at `$48` |
| Driver | `$0E` | `$30` offset of the entry table, `$38` static storage size. Table: 7 words (init, read, write, getstat, setstat, term, error), each an offset from the module start; 0 = no entry. Init and term are required. |
| File manager | `$0D` | `$30` offset of the entry table. Table: 13 words for the services `$83`–`$8F` (index = callcode − `$83`), each an offset from the table start. |

## Binding

`q9ioman_68k_bind` links the descriptor (`Q$Link` type `$0F00`), then the file manager
(`$0D00`) and the driver (`$0E00`) by the names in the descriptor, and checks all three.
On any error it unlinks what it has linked so far.

## Device table

The table lives in system memory, taken at module start: `M$DevCnt` (`$36`) of the init
module gives the number of entries; without the init module or with 0 there it has 32 entries,
the default of the reference I/O manager. Every entry has 32 bytes. File managers read the entry through the path descriptor, so the
first fields are fixed:

| Offset | Field |
|---:|---|
| +0 | driver module |
| +4 | static storage |
| +8 | device descriptor |
| +12 | file manager module |
| +16 | user count (word) |
| +18 | state: FREE, PREPARING, READY (word) |
| +20 | size of the static storage allocation |
| +24..+31 | reserved |

The static storage starts with a system part of 46 bytes: +0 port, +4 last process,
+6 busy process, +8 process to wake, +10 first open path on the device, +14 reserved.

### Attach

1. Bind the modules. The requested read/write bits must be allowed by the device mode,
   otherwise `$CB`.
2. If the descriptor is already in the table, the links of this attach are given back. A
   READY entry gets one more user; the driver is not initialized again. An entry in
   PREPARING gets `$FA` (device busy).
3. Otherwise the manager takes a free entry (none: `$CC`), marks it PREPARING and allocates
   the static storage, at least 46 bytes (`$CF` if there is no memory). It clears the
   storage, stores the port and calls the driver's init entry.
4. The entry becomes READY with one user only if the driver's init succeeds. On any failure
   everything is undone in reverse order (storage, entry, links) and the device stays
   invisible.

### Detach

- If there is more than one user, the count goes down by one.
- The last user marks the entry PREPARING and calls the driver's term entry. On success the
  manager frees the storage and the links and clears the entry. If term fails, the device
  stays attached with its user, and the error is returned.
- A detach of a free entry gets `$E1`.

Every open file manager path holds one attach of its device. A device with open paths
therefore cannot reach its last detach.

Driver entries are called with `A1` = descriptor, `A2` = static storage, `A4` = current
process, `A5` = caller's frame, `A6` = 0.

## Paths through a file manager

System paths 33–62 (30 slots). Each path owns a 256-byte path descriptor:

| Offset | Field |
|---:|---|
| `$00` | system path number (word) |
| `$02` | access mode (byte) |
| `$04` | device table entry |
| `$08` | current process id (word) |
| `$0A` | caller's register frame |
| `$0E` | buffer (file manager) |
| `$12` | group/user of the opener |
| `$16` | next path on the same device |
| `$1A` | number of users of the path (word) |
| `$1C` | last process (word) |
| `$80` | device options, copied from the initialization table of the descriptor (at most 128 bytes) |

**Open/Create:** reserve a slot, attach the device, allocate and fill the path descriptor,
chain it into the device's path list (head at +10 of the static storage), call the file
manager's open or create entry. A failure at any step undoes all steps before it.

**Other services:** the path descriptor gets the calling process and its frame, then the file
manager entry for the callcode is called. A missing entry gives `$D0`.

**Close:** the user count of the path descriptor is set to 0 before the file manager's close
entry runs. Then the descriptor is taken out of the path list and freed, and the device is
detached. This also happens when the file manager returns an error; the error is passed on.

File manager entries are called with `A1` = path descriptor, `A4` = current process, `A5` =
caller's frame, `A6` = 0.
