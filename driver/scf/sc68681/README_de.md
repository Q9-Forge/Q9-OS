# sc68681 – Konsolentreiber für SCF (68681-DUART)

Treiber für Kanal A eines 68681-DUART, in C für QCC mit einem kleinen Assembler-Einstieg. Der
Modulname `sc68681` ist der Name, den die vorhandenen Gerätedeskriptoren erwarten.

Englische Fassung: [README.md](README.md)

## Funktionen

- Eingabe per Interrupt in einen Ringpuffer mit 224 Bytes im statischen Speicher (insgesamt
  352 Bytes); Read schläft, solange der Ring leer ist, und endet bei einem tödlichen Signal
- Tastatur-Interrupt- und Quit-Zeichen senden ihre Signale an den letzten Prozess des Geräts;
  das Pausenzeichen setzt die Pausenanforderung des Echo-Geräts
- XON/XOFF halten die Ausgabe an und lassen sie weiterlaufen
- Ausgabe durch Abfragen des Senders (begrenzte Wartezeit)
- GetStat `Ready` (wartende Bytes), `Opt`, `EOF`; SetStat `SSig` (Signal bei Eingabe),
  `Relea`, `Opt`, `Open`, `Close`; andere Codes liefern `QErr$UnkSvc`
- Init setzt den Interruptvektor und trägt die Interruptroutine mit `Q$IRQ` ein; Term sperrt
  den Interrupt und trägt sie wieder aus

Fehler: `QErr$NotRdy`, `QErr$UnkSvc` und die Fehler von `Q$IRQ`.

## Dateien

| Datei | Inhalt |
|---|---|
| `q9duart.c` | der Treiber in C |
| `q9duart_68k_entry.a` | Modulkopf, Einsprungtabelle, Interrupt-Einstieg, Kernel-Adapter |
| `build.sh` | Bau mit der QCC-Kette (Modul `build/sc68681`, Besitzer 0.0) |

## Bauen

```sh
export Q9SDK=/pfad/zum/Q9-SDK
sh build.sh
```

## Offen

- Kanal B, Baudrate und Leitungseinstellungen über SetStat
- Ausgabe per Interrupt statt durch Abfragen
- Emulatortest zusammen mit dem SCF-Dateimanager
