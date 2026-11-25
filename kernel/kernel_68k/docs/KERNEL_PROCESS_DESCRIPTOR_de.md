# Belegung des Prozessdeskriptors

Englische Originalfassung mit der vollständigen Tabelle:
[KERNEL_PROCESS_DESCRIPTOR.md](KERNEL_PROCESS_DESCRIPTOR.md)

Jeder Prozess hat einen Deskriptor von 1024 Byte (`$400`, `D_ProcSz` / `Q9M_PROCDESC_SIZE`) mit den
Standardfeldern und den Q9-Erweiterungen (Grenzen des Primärspeichers, Schlafticks, Trap-Tabelle,
Debugger-Zellen).

Die Tabelle wird von `tools/q9_procdesc_map.py --write docs/KERNEL_PROCESS_DESCRIPTOR.md` erzeugt und
bei jedem Bau geprüft (`--check --doc`): kein Feld überlappt ein anderes, alle Felder liegen im
`$400`-Fenster. Die Felder stehen in der Liste `FIELDS` des Werkzeugs; wer ein Feld hinzufügt,
trägt es dort ein und erzeugt die Tabelle neu. Sie wird nicht von Hand geändert und deshalb nur
englisch geführt.
