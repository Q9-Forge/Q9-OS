# wget

Lädt eine Datei von einem Webserver.

## Aufruf

```text
wget [-O file] URL
```

## Optionen

| Option | Beschreibung |
| --- | --- |
| `-O file` | Name der neuen Datei. |
| `-?` | Zeigt die Aufrufsyntax. |

## Beschreibung

`wget` speichert die Datei unter dem letzten Teil der Adresse, sonst als `index.html`. Eine vorhandene Datei wird nicht überschrieben. Unterstützt wird `http://`, noch nicht `https://`.

## Beispiele

```text
wget http://192.168.1.20:8000/notes.txt
wget -O /dd/page http://example.com/
```

## Siehe auch

`scp`, `tftp`
