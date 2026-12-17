# q9wm – Fenster-Dateimanager

[Englische Version](README.md)

`q9wm` bedient das Grafikgerät. Jede Bitmap (jedes Bildschirmfenster) ist ein eigener Pfad.
Das Modul ist in Planung, Code gibt es noch nicht.

## Pfade

| Pfad | Bedeutung |
| --- | --- |
| `/<dev>` | Konsolenpfad: Eingabe von der Tastatur, Ausgabe an das angehängte Terminal |
| `/<dev>/<bitmap>` | eine Bitmap; Zeichenein- und -ausgabe über den Grafiktreiber |
| `/<dev>` als Verzeichnis geöffnet | ein Verzeichniseintrag je Bitmap |

Jede Bitmap verhält sich wie ein eigenes Terminal, mit eigenem Besitzer, Belegt-Kennzeichen,
Seitenzeilenzähler, eigenen Sonderzeichen und einem Eingabepuffer. Zeileneditor für
`Q$ReadLn`, Tab-Expansion und Seitenpause funktionieren wie bei [scf](../scf/README_de.md).

## Aufgabenteilung

```
q9wm (Manager, C)          Pfade, Bitmapnamen, Zeichen-E/A, Tastatur und Fokus
   |  Statuscodes + kleine Treiberschnittstelle
Grafiktreiber (C + Asm)    Bitmaps, Fensterliste, Stapelreihenfolge, Maus und Cursor
   |  Backend
   +- Display-Prozessor mit Hardware-Fenstern (der Emulator bildet ihn in Software nach)
   +- einfacher Framebuffer: Zusammensetzen in Software mit Dirty-Rechtecken
```

Der Manager bleibt hardwareunabhängig. Das Zusammensetzen gehört in den Grafiktreiber: dazu
zählen Stapelreihenfolge, Clipping und das Aufbauen der Hardware-Fensterlisten bzw. das
Kopieren in den Framebuffer.

## Kompatibilität

Statuscodes, ihre Parameter, Fehlernummern und der Bitmap-Deskriptor bleiben binärkompatibel zur
vorhandenen Grafikschnittstelle. Bestehende Programme laufen deshalb weiter. Zunächst nutzt q9wm
auch das vorhandene Layout des Treiber-Statikbereichs. Alle Zugriffe darauf liegen in einem
einzigen C-Modul. Wenn der Compositor kommt, wechselt nur dieses Modul auf eine neue
Treiberschnittstelle.

## Spezifikation

Verhalten, Datenlayouts und Schnittstellen: [docs/spec_de.md](docs/spec_de.md).

## Plan

1. q9wm für 68k in C (C-Teil und Assembler-Einsprungdatei wie bei `scf_68k`), der Tastaturleser
   `q9kbd` und ein kleiner Testtreiber: Bitmaps im RAM, ohne Zusammensetzen. Im Emulator Pfade, Bitmap anlegen,
   Lesen/Schreiben, Verzeichnis und Tastatur prüfen.
2. Den mit scf gemeinsamen Zeileneditor in gemeinsamen Code verlegen.
3. Compositor im Grafiktreiber.
