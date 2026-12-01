# Belegung des Prozessdeskriptors

Englische Hauptfassung mit der vollständigen Tabelle:
[KERNEL_PROCESS_DESCRIPTOR.md](KERNEL_PROCESS_DESCRIPTOR.md)

Jeder Prozess hat einen Deskriptor von `D_ProcSz` Byte (`$400` + Systemstackgröße aus dem
Init-Modul + `$600` Reserve des C-Kernels, aufgerundet auf 16; `$FE0` bei Init-Stackgröße `$5DC`,
q9m68k_config.h und q9m68k_tables.c). Die ersten `$400` Byte enthalten die Standardfelder und die
Q9-Erweiterungen (Grenzen des Primärspeichers, Schlafticks, Trap-Tabelle, Debugger-Zellen); der
Rest, von `$400` bis zum Ende, ist der Systemstack des Prozesses mit dem Wächter-Langwort `Q9M_SYSSTK_GUARD`
bei `$400` (siehe [USER_STATE_PLAN_de.md](USER_STATE_PLAN_de.md)).

Die Tabelle wird von `tools/q9_procdesc_map.py --write docs/KERNEL_PROCESS_DESCRIPTOR.md` erzeugt und
bei jedem Bau geprüft (`--check --doc`): kein Feld überlappt ein anderes, alle Felder liegen im
`$400`-Fenster. Die Felder stehen in der Liste `FIELDS` des Werkzeugs; wer ein Feld hinzufügt,
trägt es dort ein und erzeugt die Tabelle neu. Sie wird nicht von Hand geändert und deshalb nur
englisch geführt.
