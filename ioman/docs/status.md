# Status of the I/O manager

As of 2026-11-25. "Emulator" means checked by `tests/q9ioman_68k_emutest.a` on the 68k kernel
(both kernel variants, 59 checks); "host" means checked by the host tests.

## Services received from the kernel

| Service | Status | Notes |
|---|---|---|
| `Q$Open` | done | backends and file managers; process path = first free word; host, emulator |
| `Q$Create` | done | same path as open (create entry of the file manager); host, not in the emulator test |
| `Q$Read`, `Q$Write` | done | host; emulator for read (backend, RBF) |
| `Q$ReadLn`, `Q$WritLn` | done | host; emulator for write line (SCF) |
| `Q$Seek`, `Q$GetStt`, `Q$SetStt` | passed on | the manager forwards them; status formats belong to the file manager; host, not in the emulator test |
| `Q$Close` | done | frees the process path; host, emulator; process exit closes open paths (emulator) |
| `Q$Attach`, `Q$Detach` | done | device table, driver init/term, full undo on failure; host, emulator (test services) |
| `Q$Dup` | open | handled by the kernel, the manager is not told; needs a user count per path |
| `Q$ChgDir` | open | handled by the kernel (stores the name); no file manager call yet |
| `Q$MakDir`, `Q$Delete` | open | decoded and routed to a backend (host); not installed as entries, no file manager call |
| `Q$SGetSt` | open | system-wide status; purpose and contract to be defined |

Further services that a full system needs from the I/O side: `Q$Load` (load a module through
the file system), `Q$PErr` (print an error text), `Q$IOQu`/`Q$IODel` (I/O queue). None of them
is in the manager yet. Whether the kernel or the manager provides them is still open.

## Open items

- Relative path names and the working directories of a process (needs `Q$ChgDir`).
- `Q$Dup`: path user count, close only by the last user.
- Size of the device table from the init module instead of a fixed 16 entries.
- Locking: the tables are not protected against preemption. Calls must stay serialized until
  the kernel offers a lock; nested calls from a backend (re-entrance) are already handled.
- Waiting for a busy device or path (wake-up through the static storage fields +4..+8).
- x86 binding of the manager.
- The emulator test still runs with the boot image tools of the 68k kernel; it moves with the
  kernel's build and regression into this repository.

## Design questions

- **Control commands:** through `Q$SetStt` with their own status codes, or through a
  separate command channel? Current preference: `Q$SetStt` for control, `Q$Read`/`Q$Write`
  only for data.
- **Asynchronous I/O:** all calls are synchronous. Buffers and frames belong to the caller and
  must stay valid until the call returns; the manager keeps no copies. Asynchronous calls
  would need their own request lifetime, completion and cancel.
- **Address checks:** buffers are passed as addresses. A real range and rights check needs
  memory protection in the kernel.
