# Q$SetSys: Einordnung der Systemglobals

Englische Hauptfassung mit der vollständigen Tabelle:
[KERNEL_SETSYS_VARIABLES.md](KERNEL_SETSYS_VARIABLES.md)

`Q$SetSys` liest und ändert Systemglobals über ihren Offset (`D0.w`, `D1` = Größe 1/2/4 plus Bit 31
zum Lesen, `D2` = neuer Wert; Ausgabe `D2` = vorheriger Wert). Ändern darf nur ein Super-User
(Gruppe 0), und veränderbar sind nur Variablen, die der Kernel wirklich führt.

Dieser Kernel führt nur einen Teil der Globals an den Standardoffsets; die übrigen enthalten in seinem
Speicher andere Daten. `Q$SetSys` liefert deshalb nur Werte, die der Kernel wirklich führt, und sonst
den Fehler „unbekannter Dienst“: ein geratener Wert ist gefährlicher als ein klarer Fehler.

Die Tabelle wird von `tools/setsys_table.py --write docs/KERNEL_SETSYS_VARIABLES.md` erzeugt und bei
jedem Bau geprüft (`--check --doc`): jede Variable aus `q9m68k_sysglob.h` ist eingeordnet (lesbar,
lesbar und schreibbar, oder offen mit Begründung A–H), und jede als umgesetzt markierte Variable steht
mit ihrem Offset in `q9m68k_setsys.c`. Die Spalte „Header“ zeigt den Prüfstatus der Offsetangabe im
Header (CHECKED, LISTED, OPEN, CONFLICT). Die Tabelle wird nicht von Hand geändert und deshalb nur
englisch geführt.

Abgleich mit den Referenzwerten (02.12.2026): Ab `D_CachMode` liegen die meisten Offsets dieses Kernels
$348 unter den Referenzwerten des 68k-Systems; auf dem Referenzsystem bestätigt `D_DevCnt` bei $8F6 die
32 Geräteeinträge. Diese 45 Einträge sind im Header als `CONFLICT` mit dem Referenzoffset und dem
bisherigen Status markiert. Das Speicherlayout selbst bleibt unverändert, bis es in einem eigenen Schritt
angeglichen wird.
