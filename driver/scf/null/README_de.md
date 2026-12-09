# null – Null-Treiber

Englische Fassung: [README.md](README.md)

Gerät hinter Pipes (`/pipe`) und `/nil`: Lesen meldet Dateiende, Schreiben nimmt die Daten an und
verwirft sie, GetStat/SetStat nehmen nur `SS_Opt` an. Der 32-Bit-Treiber nutzt die gemeinsame Implementierung in `null_common/`; 68k behält seinen eigenen ABI-Einstieg. Bau: `sh build.sh` (Modul `build/nuldrv`).
