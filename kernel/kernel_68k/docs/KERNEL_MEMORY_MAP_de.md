# Kernel-Speicherbelegung (absolute Zellen)

Englische Originalfassung mit der vollständigen Tabelle: [KERNEL_MEMORY_MAP.md](KERNEL_MEMORY_MAP.md)

Der Kernel hält viele Zwischenwerte in festen Speicherzellen (`$1000`–`$3FFF` und ein
Diagnosebereich ab `$150000`). Eine Zelle ist als `equ` in `q9m68k_entry.a` und, wo C sie braucht,
als `#define` in einer `q9m68k_*.c/.h` definiert.

Die Tabelle wird von `tools/q9_scratch_map.py --write docs/KERNEL_MEMORY_MAP.md` erzeugt und bei
jedem Bau geprüft (`--check --doc`); sie wird nicht von Hand geändert und deshalb nur englisch
geführt.

**Regeln:** Jede Zelle gehört genau einer Funktion. Zwei Namen auf derselben Adresse sind nur
zulässig, wenn sie mit Begründung in `tools/q9_scratch_shared.txt` stehen (sie leben nie
gleichzeitig). Große Tabellen stehen mit ihrer Ausdehnung in `tools/q9_scratch_tables.txt`. Wer eine
Zelle hinzufügt, erzeugt die Tabelle neu und prüft die freien Lücken am Ende der Tabelle. Die Größe
einer Zelle ergibt sich aus ihrem Kommentar (Bereich `$A-$B`, `up to $B`, `N x Q9_u32`, `N bytes`,
`.b`/`Q9_u8`, `.w`/`Q9_u16`), sonst 4 Byte.
