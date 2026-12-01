# Native ARM64 SCF

The lowercase `scf` FMan module implements character I/O in C over the
lowercase `scpl011` C driver. It is a small native profile alongside the
existing 68k SCF; it does not interpret 68k structures or assembly frames.
Kernel-supplied state holds open-path modes and edited input lines.
IOMan owns process-local descriptors and references. The driver owns PL011
register access; SCF owns character and line behavior.

Raw Read/Write preserve bytes except configured keyboard interrupt/quit input. Read returns available bytes and asks the
scheduler to wait if none are available. ReadLn retains its line across
waits, echoes input, handles BS/DEL erase, Ctrl-U erase line, initial Ctrl-D
EOF, and CR/LF line completion. WritLn consumes through CR and appends LF.
The shell now uses ReadLn. Reads across paths on the same unit are serialized
until the pending request completes or is canceled. Configured v_intr/v_quit
characters end a read with EOS_BSIG and signal its reader through the kernel.
An intercept can print while SCF retains and redraws the pending line.
Full OS-9 terminal options and flow control remain future work. Path-option GetStt/SetStt are supported; other status calls remain unsupported. Driver input is polled during scheduling; output is polled synchronously.

The `term` Desc module now supplies path and logical-unit option defaults.
Their organization follows portable OS-9 SCF rather than the older 68k option
byte table. `scf_options.h` defines Q9's LP64 representation and supported
subset; this does not claim identical Microware ARM binary structures or full
SCF behavior. See [descriptor details](../../../driver/scf/scpl011/desc/README.md).

`tmode` uses the public native path-option services. A set validates a temporary
copy before replacing the selected path's options. Fresh opens retain descriptor
defaults and inherited/duplicate references share updates. EOR is read-only;
runtime column/error values cannot be overwritten. Unsupported fields and
mapped pointers are rejected. A pending reader prevents option changes.
