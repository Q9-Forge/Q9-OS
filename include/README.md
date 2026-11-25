# include

Interface definitions of the Q9 system that the kernel, the I/O manager,
file managers and drivers share. One file per CPU where layouts or numbers
differ; the names are the same on every CPU.

German version: [README_de.md](README_de.md)

| File | Content |
|---|---|
| `q9module_x86.h` | module header of every module, module types, languages, attributes, access permissions, header check constants |
| `q9io_x86.h` | I/O interface for 32-bit x86: device types, device descriptor part, device table entry, path descriptor header, I/O process descriptor, alias list, interrupt polling entry |
| `q9fman_x86.h` | dispatch table of a file manager (order of the 16 entries) |
| `q9iosvc_x86.h` | I/O service numbers (128–167) and their parameter blocks, packed to 2 bytes: offsets and structures |

Layouts and numbers are part of the Q9 interface: existing programs and
modules depend on them, so they must not change. `q9io_x86.h` checks every
offset at compile time (C11, i386 target).
