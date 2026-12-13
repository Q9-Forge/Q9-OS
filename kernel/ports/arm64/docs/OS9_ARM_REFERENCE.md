# OS-9 ARM reference: init and device descriptors

## Evidence and limits

Inspected on 2026-12-01: a BananaPro SD-card ROM identifying itself as
`OS-9/ARMv7 V6.2`. Its zlib payload contains 274 module occurrences, including
255 distinct names. All 274 payload modules and 20 bootstrap modules passed
Q9's common revision-2 header/parity/CRC checks. This establishes common
container integrity, not compatible executable code or internal structures.

The original files and extracted modules remain outside this repository in a
private local reference directory. No Microware binary or implementation code
is included here. The card was read without writing its contents; the second
partition was inaccessible with current raw-device permissions. Findings apply
to this image, not every OS-9 ARM release. No reference code was executed.

Reproducibility identifiers (SHA-256 of extracted modules):

- `init`: `dc2ea43f96a6c9183c3637ffc178d23e8b04826a47b86366e83e25c4751f4ee0`
- `term`: `ec993fc9dc03043c5d051af781154ef30bfe6e5d73d7be97466a60be1f94e96b`
- `t1`: `901ff252a83d6c30f821c725e4df9323c9145ae641af3907d6cd8889398ce71a`
- `sd02`: `b54da09a7a337aa691a68855af723a22f2386b6d3106a2eeff9aeb277cfe3dc3`

All record offsets below are relative to the record named by `m_exec`, which
is `0x58` in these reference modules. String values are resolved from bounded,
module-relative offsets. Uncertain field meanings are identified explicitly.

## Init

The reference's string fields from `+0x0c` through `+0x34` resolve using the
same offsets as Q9's packed init profile. Its numeric fields from `+0x3c`
through `+0x4e`, and pending-signal count at `+0x58`, also decode coherently.

| Field | Reference image | Q9 ARM64 default / support |
|---|---|---|
| First program | `mshell` | Configurable; defaults to `sysgo` |
| System device | `/sd02` | Configurable; defaults to `/dd` |
| Console | `/term` | Configurable; defaults to `/term` |
| I/O manager | `Ioman` | Configurable; defaults to `ioman` |
| Initial process entries | 64 | 16 initially, expandable; 64 is already configurable |
| System path entries | 64 | 64 |
| Event entries | 32 | 0 required; event services are missing |
| Clock ticks per second | 1000 | 100 required |
| Ticks per slice | 10 | 1 by default |
| Slice duration | 10 ms | 10 ms |
| Initial priority | 128 | 128 |
| Minimum priority / maximum age | 0 / 0 | 0 / 0 |
| Dispatch table entries | 256 | 256 |
| Maximum pending signals | 32 | 32 |
| Extension list | Nonempty | Rejected by the current supported profile |
| Init module language byte | 0 | Generated as 1; boot-module policy requires 1 |

Different default device/program names and initial table sizes are configuration
choices. They do not by themselves identify missing kernel behavior. Tick
rates differ, but default time slices have the same real duration.

### Concrete record-layout mismatch

Q9's encoder, ARM64 validator and shared init decoder locate the pre-I/O string
pointer at `+0x5a`. Reading that location in the reference yields `0x02f50000`,
outside its 1,048-byte module. Reading `+0x5c` yields `0x000002f5`, which resolves
to a valid list of boot/platform module names. Bytes `+0x5a..+0x5b` are zero.

The observed four-byte alignment is consistent with a naturally aligned ARM32
record. Identifying the `+0x5c` field as pre-I/O is an inference from its position
and contents; confirm its name and layout against SDK definitions before changing
Q9. The following word at `+0x60` is `0xd0`; its meaning is not established by
this inspection. Q9 currently treats overlapping bytes as unsupported/reserved.
Do not simply move one field and assume the remaining record is compatible.

### String-boundary mismatch

Q9's ARM64 init validator limits all configuration strings to bytes before
`m_name`. The reference's `m_name` is `0x3ff`, but its accounting-name pointer
at record `+0x34` is `0x404`, resolving to an empty string before the CRC.
Thus a nonzero pointer to an empty string is valid in this reference even when
it follows the module's own name. Moving the pre-I/O field alone would still
leave this input rejected. Review bounds against the module/CRC and actual
record/table regions rather than treating `m_name` as the universal string end.

The reference's initial parameters also request environment setup, aliases, a
background service, combined path redirection and a startup script. Those need
separate shell/service capability checks; Q9's configurable initial program
alone does not supply them.

## Device descriptor common record

Manager and driver pointers below resolve to valid module-name strings across
all seven inspected descriptors. Q9 intentionally uses LP64 fields and its own
configuration extension, so it is not a binary decoder for these ARM32 records.

| Common field | Reference ARM32 offset / width | Q9 LP64 offset / width |
|---|---|---|
| Port | `+0x00`, 4 bytes | `+0x00`, 8 bytes |
| Logical unit | `+0x04`, 2 bytes | `+0x08`, 2 bytes |
| System path size | `+0x06`, 2 bytes | `+0x0a`, 2 bytes |
| Device type | `+0x08`, 2 bytes | `+0x0c`, 2 bytes |
| Mode | `+0x0a`, 2 bytes | `+0x0e`, 2 bytes |
| File-manager name offset | `+0x0c`, 4 bytes | `+0x10`, 4 bytes |
| Driver name offset | `+0x10`, 4 bytes | `+0x14`, 4 bytes |
| Class | `+0x14`, 2 bytes | `+0x18`, 2 bytes |

| Reference descriptor | Manager / driver | LU | Path size | Raw mode |
|---|---|---:|---:|---|
| `term` | `scf` / `scusbkbd` | 0 | 564 | `0x2003` |
| `t1` | `scf` / `sc16550` | 0 | 564 | `0x2003` |
| `uk0` | `scf` / `scusbkbd` | 0 | 564 | `0x2003` |
| `sd0` | `rbf` / `rbalwmmc` | 0 | 360 | `0xffff` |
| `sd01` | `rbf` / `rbalwmmc` | 1 | 360 | `0xffff` |
| `sd02` | `rbf` / `rbalwmmc` | 2 | 360 | `0xffff` |
| `r0` | `rbf` / `ram` | 0 | 360 | `0xffff` |

Q9's `term` uses `scf`/`scpl011`, LU 0, path size 832 and mode 3.
Its default `/dd` uses `rfm`/`dwio`, a Q9-specific type `0x8000`, and mode 3.
The reference RBF descriptors have type 1 and class 2; SCF has type 0 and class 1.
The disk logical-unit sequence 0/1/2 is observed; partition-selection semantics
have not been verified. The extra mode bits require definition before assigning
semantics or filtering them down to Q9's supported mode bits.

All seven reference descriptors declare nonzero private-data size and nonzero
`m_idata`/`m_idref` offsets. For example, `t1` declares 1,880 private bytes with
tables at module offsets 136/828; `sd02` declares 320 bytes with tables at 220/548.
Q9 native descriptors instead embed its fixed option structures and configuration
extension and declare no private data or relocation tables. Q9's boot policy
rejects relocated non-program modules. Supporting the reference descriptors
therefore needs more than adjusting the port width or common-record offsets.
Their initialized-data encoding was not decoded in this inspection.

The common-record name offsets also demonstrate flexible string ordering.
In `term`, `m_name` is `0x81`, while the file-manager string `scf` starts at
`0x8a`. Q9's descriptor parsers require manager/driver strings to precede
`m_name`; this assumption would reject the reference even after field-width
translation. An importer needs independent, bounded module-string validation.

`term` also has a pointer at record `+0x18` resolving to `vdp`. This is evidence
of a descriptor relationship; its exact input/output semantics remain unverified.

## Recommended implementation order

1. Verify the complete ARM init record against SDK definitions. Add independently
   constructed, synthetic layout tests, then decide whether Q9 adopts that layout
   or explicitly versions its packed native profile. Address language-0 init
   policy, string-pool bounds and the observed `+0x5c` field together with
   surrounding fields.
2. Specify and implement extension/pre-I/O module initialization order. Keep
   unsupported requests explicit until those hooks exist.
3. Remove fixed 100 Hz assumptions before allowing arbitrary configured tick
   rates. Check sleep, accounting, wall time and scheduler conversions in real
   time units; preserve the current 10 ms default slice.
4. Define descriptor translation separately from executable compatibility.
   Verify initialized-data/relocation formats and mode flags, then choose an
   ARM32 import/inspection tool or a documented AArch64 native mapping. Keep
   hardware-specific addresses and drivers out of generic compatibility rules.
5. Prioritize event services and RBF-backed storage as functionality gaps.
   Native SD/MMC and USB-console hardware support are separate board projects;
   this inspection does not resume the paused Raspberry Pi work.

This report changes no runtime behavior and makes no claim that ARM32 Microware
programs or drivers can execute in Q9's current AArch64 native ABI.
