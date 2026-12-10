# null – null driver

German version: [README_de.md](README_de.md)

Device behind pipes (`/pipe`) and `/nil`: Read reports end of file, Write accepts and discards
the data, GetStat/SetStat accept only `SS_Opt`. The x86 and ESP32 32-bit ports share the implementation in `null_common/`; 68k retains its separate ABI entry. Build: `sh build.sh` (module `build/nuldrv`).
