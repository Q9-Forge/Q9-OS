# Native IOMan for ARM64 and RV64

`ioman` is a lowercase, resident Sys module written in C. It links the existing
CPU-neutral [path-table core](../core/q9ioman.c) without altering the 68k interfaces.
The adapter supplies 64 system paths and 32 process-local paths per process,
reference counts, inherited paths, dup and last-close/exit cleanup. Core
operation arguments carry counts and status values; native pointers remain
in the adapter context, so 64-bit user buffers are never truncated.

IOMan resolves the requested descriptor and links its manager and driver
on first use. The kernel opens paths 0, 1 and 2 using the init configuration.
The descriptor determines the console and disk bindings.

| Target | Console | Disk |
| --- | --- | --- |
| ARM64 QEMU virt | SCF with SCPL011 | RFM with DWIO |
| RV64 QEMU virt | SCF with SC16550 | RFM with DWIO |
| Pi 400 SD | SCF with SCPICNS | FATFM with SDPI |

The kernel validates pointers and transfer limits and dispatches the native
I/O services. A pending SCF read is retried by the scheduler, including edited
ReadLn state. Readers sharing a path are serialized while a read is pending; SCF also
serializes pending line reads across separate paths on the same console unit.
Legacy console calls are compatibility wrappers around the same IOMan paths;
bootstrap and fault diagnostics still have direct UART output.

See [ABI](../../kernel/ports/arm64/ABI.md) for registers, errors and limits.
Each local volume gets a private manager instance. Aliases with the same
driver, manager, partition and access mode share that instance. A conflicting
binding fails without changing the first mount. A rejected startup releases
the tentative manager allocation. Successful mounts and their hardware
remain available across last close and reopen until shutdown.

A selector can ask the kernel to register a numbered descriptor. The
driver selects a free unit. Closing the final path releases the device
unless an explicit attachment remains. The descriptor stays registered.
Serial-only images include the selector but need a window driver to open it.

The process report does not yet expose its I/O pathlist.

Remote requests use copied, per-process jobs. Each job allocates only its header
and the pathname/payload bytes required by the operation. Pathnames include
the terminator; requests without names reserve no pathname storage. RFM queues them and yields its
private worker while waiting for completion interrupts; the kernel sleeps only
the requester. Service tokens prevent retransmission when the SVC resumes.
Queued cancellation preserves other requests; active cancellation retires the
stream. Process exit defers remote closes without waiting on the host.
`tests/async_io_test.py` verifies delayed replies, scheduling, FIFO ordering,
cancellation and deadlines.

Verification from the repository root:

```sh
python3 kernel/ports/arm64/tests/console_test.py
python3 kernel/ports/arm64/tests/rfm_test.py
python3 kernel/ports/arm64/tests/boot_validation_test.py
```

The real-server RFM suite also checks cooked SCF input/editing across waits,
WritLn CR/LF, mode errors, shared file position, dup/close independence,
process path exhaustion/exit cleanup, file `dump` and foreign-module `ident`.
Existing core host tests remain under `make -C ioman test`.

Descriptor source and format: [term](../../driver/scf/scpl011/desc/README.md).
SCF devices attach on demand. IOMan releases a logical device after the last path and
explicit attachment go away. The diagnostic console stays attached. Shared physical
drivers and system mounts have separate lifetimes.

SCF path-option GetStt/SetStt and `tmode` are now supported. Updates are atomic,
validated and rejected while a read is pending. Lazy descriptor attachment is
used for both SCF and RFM; no backend prefix or module name is hardcoded for
`dd`. Native remote descriptor details: [dwio](../../driver/remote/dwio/README.md).

IOMan stores current data/execution pathnames as sized, immutable strings with
reference counts. Fork shares the strings; ChgDir replaces only the caller's
reference after validation succeeds. A pending ChgDir owns a sized replacement
and releases it on failure or cancellation. The public directory snapshot
still returns two zero-filled 256-byte fields. The kernel passes
the initial system-device directory at process registration; children inherit
copies. Relative opens choose data or execution context by mode flag 0x04. I$ChgDir
validates the new directory before committing. Canonical paths normalize dot
and multi-dot parents without traversing above a device root. Snapshot queries
back `pwd`; shell `chd`/`chx` change only the shell's state. Host rename tracking
and persistent RFM directory cookies are future work.

The per-process adapter record is 120 bytes (128 arena bytes), down from
856 bytes (864 rounded). Fork adds no pathname allocation. A new root process
with both directories set to `/dd` uses one shared 16-byte arena string.
`tests/path_storage_test.py` checks inheritance, independent changes, parent
exit, ChgDir retries/cancellation, name limits and allocation-failure cleanup
under ASan/UBSan.

Source organization: `ioman.c` owns adapter state and the module entry;
`console_paths.h` supplies SCF-backed path operations; `remote_jobs.h` owns
queued remote requests; `process_paths.h` owns inheritance and cleanup;
`path_services.h` resolves names and dispatches path/directory services; and
`device_attach.h` validates descriptors and attaches module backends. They
are private implementation headers in one translation unit, retaining static
linkage and optimization across the adapter. The source split preserves the
packaged module bytes and all public/native interfaces.

Descriptor field reads use the kernel's shared `module_bytes.h` helpers, and
callback bounds use `module_native.h`. The callback validator remains out of
line to share its code across attachment checks. Packaged IOMan size drops from
20,144 to 19,536 bytes with the current compiler; native interfaces are unchanged.
