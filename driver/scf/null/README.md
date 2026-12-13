# SCF null driver

[Deutsch](README_de.md)

The x86 and ESP32 images use [`/null`](../../../tools/image/common/desc_n0.S).
The 68K minimal image uses `/nil`. Reads report EOF. Writes discard the data
and succeed.

| Target | Source | Build from this directory |
| --- | --- | --- |
| x86 | [shared C driver](q9null.c) and [x86 entry](../../../kernel/ports/x86/char_entry.S) | `sh ../../../tools/image/x86/build_char.sh nuldrv` creates `../../../tools/image/x86/build/nuldrv/nuldrv` |
| ESP32 | [shared C driver](q9null.c) and [SCF adapter](../../../manager/scf/scf_common/char_adapter.c) | The [ESP32 module builder](../../../kernel/ports/esp32/modules.py) packages `nuldrv` |
| 68K | [68K driver and entry](68k/) | Set `Q9SDK` and run `sh build.sh` to create `build/null` |

The 68K driver handles GetStat and SetStat directly and accepts only `SS_Opt`.
