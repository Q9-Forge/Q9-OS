# Tastaturbelegungen

[English version](README.md)

Die USB-Tastaturtreiber übersetzen mit der eingebauten US-Belegung.
`setkey de` lädt aus `/dd/SYS/KEYMAPS` eine andere Belegung für die
Buchstaben-, Ziffern- und Satzzeichentasten. Alle anderen Tasten (Enter,
Escape, Cursor-, Funktions- und Ziffernblocktasten) behalten die eingebaute
Übersetzung.

## Weg einer Belegung

1. Jede Textdatei hier beschreibt eine Belegung. `tools/image/common/keymaps.py`
   übersetzt sie in einen Datensatz `struct q9_keymap` ([q9keymap.h](../../../include/q9keymap.h)).
   Die gemeinsame grafische Distribution legt die Datensätze in `/dd/SYS/KEYMAPS` ab.
2. `setkey` schickt den Datensatz mit dem `Q$SetStt`-Code `Q9A_SS_KEYMAP` an
   `/term`. Der Kernel prüft den Puffer wie bei anderen Codes von `0x7300`
   bis `0x73FF`.
3. Der native SCF-Manager reicht Codes, die er nicht selbst behandelt, an das
   optionale `set_status` des Treibers weiter. `scpicns` gibt den Datensatz
   mit `Q9D_KEYMAP_SET` an die Tastatur der Hauptkonsole.
4. `usbhost` (Pi 400) und `usbpc` (natives x86-64) prüfen den Datensatz und
   behalten eine Kopie. `hid.c` übersetzt danach damit.

`setkey us` schickt nur den Namen `us` und stellt die eingebaute Belegung
wieder her.

## Dateiformat

```text
name de
altgr yes
# usage plain shift altgr [caps]
28 z Z -- caps
20 q Q @  caps
```

- `usage` ist die dezimale HID-Tastaturnummer. HID benennt die Tasten nach
  der US-Belegung, deshalb ist Nummer 28 auf einer deutschen Tastatur die
  Taste mit der Aufschrift Z.
- Ein Zeichenfeld ist ein druckbares Zeichen aus ASCII oder Latin-1, `€`,
  `0xNN` für ein anderes Byte oder `--` für kein Zeichen.
- `caps` lässt die Feststelltaste bei dieser Taste wie Shift wirken.
- `altgr yes` macht die rechte Alt-Taste zur AltGr-Taste. Die linke Alt-Taste
  behält die Fenster-Kürzel und das Escape-Präfix.
- Belegbar sind die Nummern 4 bis 39, 45 bis 56 und 100 (die zusätzliche
  ISO-Taste).

Im Datensatz steht je Zeichen ein Byte: ASCII, Latin-1 ab `0xA0` und `0x80`
für das Euro-Zeichen. Der Tastaturtreiber schickt alles außerhalb von ASCII als
UTF-8, `ä` zum Beispiel als `C3 A4`. Der Zeileneditor von SCF und `q9sh`
behandeln diese Bytes als ein Zeichen.

## Grenzen

Die Belegung gilt für USB-Tastaturen hinter `scpicns`/`scpc` auf den nativen
64-Bit-Systemen. Pi Zero und die 32-Bit-PC-Konsole nehmen noch keine
Belegungen an. `python3 driver/usb/tests/usb_host_test.py` prüft die
Übersetzung, `kernel/ports/x86_64/test_keymap.py` den ganzen Weg in QEMU.
