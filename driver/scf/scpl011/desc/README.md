# term device descriptor

`term.json` builds the lowercase, non-executable Desc module `term.mod`.
It has the ARM-family sync, common header parity and whole-module CRC-24.
`mdir -e`, `ident -m term` and `dump -m term` inspect it as a resident module.
Ident labels its entry field `Descriptor off:` because it points to constants.

The kernel reads `init.console` and calls the system-state I$Open service for
initial process paths 0/1/2. IOMan does not read init or receive its console
setting at initialization. On the first open it resolves the descriptor by
the requested device name, then links and checks the named file manager and
driver. Attachment initializes the driver and SCF from descriptor settings.
Children inherit path references; they do not repeat bootstrap configuration.

The descriptor follows the documented portable OS-9 organization:
[dd_com](https://manualzz.com/doc/o/p47br/microware-2.2-os-9-operating-system-technical-manual-device-descriptor-modules)
and [SCF descriptor/path/LU options](https://www.manualzz.com/doc/o/br8m5/microware-porting-guide-os-9-porting-guide-chapter-9--creating-an-scf-device-driver).
The common table is at the module's entry offset: a 64-bit port, 16-bit unit,
path-size/type/mode fields, 32-bit manager/driver name offsets, class and
reserved fields. Its SCF extension reserves alternate-output information.
A Q9 version-1 extension stores path/LU option offsets and PL011 settings.
All strings and offsets are bounded; module reference names must be lowercase.

The native LP64 path-option structure contains an option size, a 32-entry
control map, editing/output settings and runtime fields. The logical-unit
option structure is separate. The supported subset covers echo, case,
backspace/delete-line, EOF/EOR, automatic LF, bell and null padding. Options
are copied afresh to each open path. Mapped strings, other cursor-editing
functions, insert mode, tabs, paging, flow control, signals are not implemented; unsupported settings are
rejected. Runtime path editing uses I$GetStt/I$SetStt and `tmode`. Raw transfers preserve bytes. This is not complete Microware SCF.

This is a Q9 native ARM64 descriptor profile, not a verified Microware ARM
binary layout. In particular, LP64 alignment/pointer widths, the configuration
extension and mapping-type numeric values are Q9 assignments. The documented
editing-function codes are used for the implemented functions. Vendor ARM32
descriptors cannot simply be used as native Q9 ARM64 descriptors.

The PL011 profile validates port 0x09000000, IRQ 33 and 24 MHz clock before
MMIO. It configures the requested baud (default 115200) as 8N1 with FIFOs;
input/output remain polled. The IRQ value is retained for future interrupt
support. An invalid device address cannot cause arbitrary MMIO access.

`Q9A_TERM_CONFIG=/path/to/config.json` selects another descriptor definition.
Its name must match the console name selected by `Q9A_INIT_CONFIG`.
Descriptor-only name changes do not implicitly change init.
The boot tests prove this with a renamed `/tty0` console.

```sh
python3 kernel/kernel_arm64/tests/descriptor_test.py
python3 kernel/kernel_arm64/tests/boot_validation_test.py
```
