# ARM64 DriveWire RFM file manager

`rfm` is a separately packaged, reentrant FMan module for native ARM64 IOMan.
It provides CREATE/OPEN/DELETE, READ/READLN, WRITE/WRITLN, SEEK, metadata and
CLOSE through the existing Swift DriveWire RFM extension. The kernel supplies
mutable state; module images have no mutable BSS. RFM is not an EL0 program.

The `dd` descriptor names `rfm` and the dedicated `dwio` byte-transport driver.
IOMan links these on first use. DWIO uses QEMU virt's modern virtio-console;
PL011 remains the shell console. There is no sector protocol or guest disk
filesystem. Native process paths and reference counts are owned by IOMan;
only a final close releases the corresponding wire handle.

## Run

From Q9-OS:

```sh
sh kernel/kernel_arm64/run_rfm.sh
```

The launcher starts the sibling Swift DriveWire release server and connects
QEMU. Default host files are under `kernel/kernel_arm64/build/rfm-share/DD`.
Pass another share directory containing `DD`, or set `Q9A_DRIVEWIRE_SERVER`
and `Q9A_DRIVEWIRE_PORT`. Rebuild the server from `DriveWire/swift` with
`swift build -c release` when updating protocol support.

```text
dir /dd
ident /dd/init.mod
mdir > modules.txt
echo -z < modules.txt
del modules.txt
```

## Modes and file behavior

Read, write and update modes are supported. Mode zero permits metadata queries
without read permission and denies data I/O. Execute mode (0x04) requires host
execute permission and selects the execution directory for relative paths.
Exclusive mode (0x40) blocks independent opens until the final inherited or
duplicated reference closes. File identity checks include aliases within the
connection. Directory access is read-only and requires the directory flag.
Permissions use the server account, not emulated OS-9 user/group identities.

CREATE truncates by default. EXCL (0x10) creates atomically or returns 218 if
present. APPEND (0x20) opens at EOF without truncating. DELETE returns 253 while
the file has a live RFM path. Creation attributes and initial-size parameters
remain unsupported. SS.Size, SS.Pos, SS.EOF and directory FDInf are supported;
unknown status codes are rejected without wire I/O.

IOMan resolves relative names in per-process data/execution directories and
normalizes multi-dot parents, clamping traversal at the selected device root.
Device names are case-insensitive; filename case is preserved. Guest path
limits are 255 bytes, transfers 4096 bytes, and positions/sizes 32 bits.
RFM has 32 wire handles. Directory enumeration supports at most 512 visible
entries and supplies OS-9-style records rather than disk sectors.

## Protocol and limitations

OP_RFM is D6. Context CREATE/OPEN/DELETE use 11/12/15, an absolute ASCII name,
a zero directory cookie and a CR terminator. Status-bearing READ/READLN use
17/19 with a big-endian two-byte count. Their reply contains status, a two-byte
actual count and payload. EOF is 211; host read failure is 245; invalid paths
are 201. Zero-length reads succeed. Legacy read framing remains available to
older clients. SEEK is 06, GETSTT 0B and CLOSE 0D.

WRITE/WRITLN (08/0A) have no acknowledgement, so successful submission cannot
prove host filesystem success. Transactions poll with IRQs masked, bounded to
500 ms. A failed stream is retired until reboot, preventing stale responses
from contaminating later transactions. Other processes pause during a remote
transaction. Asynchronous I/O, disk-backed module loading, persistent directory
cookies and additional file services remain future work.

## Verification

`python3 kernel/kernel_arm64/tests/rfm_test.py` builds and exercises the actual
QEMU guest against the Swift server. It checks binary reads, EOF/errors,
metadata, directories, path inheritance and duplication, exclusive access,
execute permissions, creation, deletion, shell redirection, timeout recovery
and process cleanup. Logs are written beneath `build/rfm-test`.
