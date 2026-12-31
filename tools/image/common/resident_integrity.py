"""Check sealed Q9 modules through a guest shell or an SSH command runner."""
import re

_IDENT_ROW = re.compile(
    rb"^\s*\d+\s+\$[0-9a-fA-F]{4}\s+\$[0-9a-fA-F]{4}\s+"
    rb"\$([0-9a-fA-F]{6})\s+([.?])\s+(\S+)\s*$"
)
_MODULE_NAME = re.compile(rb"[A-Za-z0-9_][A-Za-z0-9_.-]*")


def resident_snapshot(command, *, transient_mdir=False):
    """Return (module name, CRC) pairs after checking every listed image.

    The command callback sends one command and returns its output as bytes.
    With a disk-loaded directory utility, mdir itself can leave memory when
    the listing completes. In that case validate its sealed disk copy.
    ident is always checked, including when it loads itself from disk.
    """
    directory = bytes(command("mdir -u"))
    if not directory.endswith((b"\n", b"\r", b"q9$ ")):
        raise AssertionError(f"truncated resident module directory: {directory!r}")
    names = []
    for row in directory.splitlines():
        name = row.strip()
        if name in (b"", b"mdir -u", b"q9$", b"q9$ mdir -u"):
            continue
        if not _MODULE_NAME.fullmatch(name):
            raise AssertionError(f"unexpected resident directory row: {row!r}")
        names.append(name)
    if transient_mdir and any(name.lower() == b"mdir" for name in names):
        output = command("ident /dd/CMDS/mdir")
        if b"Good CRC" not in output or b"Good parity" not in output:
            raise AssertionError(f"bad disk-loaded mdir image: {output!r}")
        names = [name for name in names if name.lower() != b"mdir"]
    if not names or not any(name.lower() in (b"kernel", b"q9kernel") for name in names):
        raise AssertionError(f"missing kernel in resident module directory: {names!r}")
    if len(set(name.lower() for name in names)) != len(names):
        raise AssertionError(f"ambiguous resident module names: {names!r}")
    if b"ident" not in [name.lower() for name in names]:
        names.append(b"ident")

    snapshot = {}
    for offset in range(0, len(names), 8):
        batch = names[offset:offset+8]
        command_line = "ident -q -m " + b" ".join(batch).decode("ascii")
        output = command(command_line)
        rows = [match.groups() for row in output.splitlines()
                if (match := _IDENT_ROW.fullmatch(row))]
        if [name.lower() for _, _, name in rows] != [name.lower() for name in batch]:
            raise AssertionError(f"incomplete resident module checks for {batch!r}: {output!r}")
        for crc, status, name in rows:
            if status != b".":
                raise AssertionError(f"bad resident CRC or header parity for {name.decode()}: {output!r}")
            snapshot[name.decode().lower()] = crc.decode().upper()
    return snapshot


def assert_resident_unchanged(before, after):
    """Check modules present at both checkpoints, including the kernel.

    Every later module has already been validated by resident_snapshot.
    Modules unloaded by the workload are outside the later snapshot.
    """
    if not ({"kernel", "q9kernel"} & before.keys() & after.keys()):
        raise AssertionError("resident kernel disappeared")
    changed = {name: (before[name], after[name]) for name in before.keys() & after.keys()
               if before[name] != after[name]}
    if changed:
        raise AssertionError(f"resident modules were resealed with different CRCs: {changed!r}")
