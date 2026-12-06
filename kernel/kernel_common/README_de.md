# kernel_common

Englische Version: [README.md](README.md)

CPU-unabhängige Kernel-Bausteine, die von `kernel_68k`, `kernel_x86` und `kernel_arm64` gemeinsam
genutzt werden. Alle Quellen sind reines C89/C11 mit Typen fester Breite (`uint8_t`, `uint16_t`,
`uint32_t`, `size_t`) und byteweisem Speicherzugriff, sodass sie auf Big-Endian-68k,
Little-Endian-x86/ARM64 sowie auf 64-Bit-Host-Tests identisch bauen und laufen.

## Namensschema

Alle Dateien, Makros und Funktionen in diesem Verzeichnis tragen das Präfix `q9k_` bzw. `Q9K_`:

- `q9k_base.h`: Typen fester Breite (mit `Q9K_NO_STDINT`-Fallback für Compiler ohne `<stdint.h>`),
  Linkage-Makros (`Q9K_API`, `Q9K_PRIVATE`) und Wahrheitswerte (`Q9K_FALSE`, `Q9K_TRUE`).
- `q9k_endian.h` / `q9k_endian.c`: alignment- und byte-order-unabhängige 16- und 32-Bit-Lese- und
  Schreibhelfer für Big-Endian und Little-Endian (`q9k_read_u16_be`, `q9k_read_u16_le`,
  `q9k_read_u32_be`, `q9k_read_u32_le`, `q9k_write_u16_be`, `q9k_write_u16_le`,
  `q9k_write_u32_be`, `q9k_write_u32_le`).
- `q9k_modcheck.h` / `q9k_modcheck.c`: Integritätsprüfungen für Q9-System-Module:
  - 24-Bit-Modul-CRC (Polynom `0x800063`, Startwert `0xFFFFFF`, gültiger Rest `0x800FE3`):
    `q9k_crc24_update`, `q9k_crc24_check`, `q9k_crc24_check_word`, `q9k_crc24_store`,
    `q9k_crc24_store_word`.
  - 16-Bit-Kopfparität (XOR aller Kopfwörter ergibt `0xFFFF`):
    `q9k_header_parity_ok_be16`, `q9k_header_parity_ok_le16`,
    `q9k_header_parity_set_be16`, `q9k_header_parity_set_le16`.

## Linkage-Modi und Einbindung der drei Kernel

Die drei Q9-OS-Kernel nutzen sehr unterschiedliche Toolchains und Build-Verfahren. `q9k_base.h`
unterstützt beide Modelle aus derselben Implementierung ohne Code-Duplikation:

1. **Externe Linkage (Standard):**
   Jede `q9k_*.c`-Datei wird einmal kompiliert und mit dem Kernel gelinkt.
   - `kernel_68k`: `build.sh` kopiert `q9k_*.h` und `q9k_*.c` ins Build-Verzeichnis, setzt
     `-dQ9K_NO_STDINT` für den 68k-Cross-Compiler und linkt `q9k_endian` sowie `q9k_modcheck` am
     Ende von `CFILES`. `q9m68k_modcheck.c` und `q9m68k_moddir.c` delegieren Endian-Zugriffe,
     Modul-CRC und Big-Endian-Kopfparität an `kernel_common`.
2. **Header-only-Modus (`Q9K_HEADER_ONLY`):**
   Wird `Q9K_HEADER_ONLY` vor dem Einbinden eines `q9k_*.h`-Headers definiert, werden alle
   `q9k_`-Funktionen zu `static inline` und der Header zieht die zugehörige `q9k_*.c`-Datei ein.
   - `kernel_68k`-Host-Tests (`tests/run_hosttests.sh`): übergeben `-DQ9K_HEADER_ONLY` und
     `-I../kernel_common`, sodass jede einzelne Host-Testdatei ohne zusätzliche Link-Objekte baut.
   - `kernel_x86`: `q9x86_module.c`, `q9x86_modfix.c`, `q9x86_info.c` und `q9x86_load.c` binden
     `../kernel_common/q9k_*.h` mit `Q9K_HEADER_ONLY` ein. Dadurch funktionieren auch externe
     Aufrufer von `q9x86_module.c` (wie `ioman_x86` und `kernel_arm64`-Host-Tests) ohne
     zusätzliche Include-Flags.
   - `kernel_arm64`: `module_bytes.h` und `module_format.h` binden `../kernel_common/q9k_*.h`
     mit `Q9K_HEADER_ONLY` ein und passen damit nahtlos in den Header-basierten ARM64-Unity-Build
     und alle Host-/QEMU-Tests.

## Host-Tests ausführen

```sh
sh kernel/kernel_common/tests/run_tests.sh
```

Das Testskript kompiliert und startet `tests/test_q9k_modcheck.c` mit
`-Wall -Wextra -Werror -pedantic` in sechs Konfigurationen: C89 und C11, jeweils mit externer
Linkage, `Q9K_HEADER_ONLY` und `Q9K_NO_STDINT`.
