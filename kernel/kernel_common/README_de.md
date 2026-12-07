# kernel_common

Englische Version: [README.md](README.md)

CPU-unabhängige Kernel-Bausteine, die von `kernel_68k`, `kernel_x86` und `kernel_arm64` gemeinsam
genutzt werden. Alle Quellen sind reines C89/C11 mit Typen fester Breite (`uint8_t`, `uint16_t`,
`uint32_t`, `size_t`) und byteweisem Speicherzugriff, sodass sie auf Big-Endian-68k,
Little-Endian-x86/ARM64 sowie auf 64-Bit-Host-Tests identisch bauen und laufen.

## Namensschema

Alle Dateien, Makros und Funktionen in diesem Verzeichnis tragen das Präfix `q9k_` bzw. `Q9K_`:

- `q9k_base.h`: Typen fester Breite (mit `Q9K_NO_STDINT`-Fallback für Compiler ohne `<stdint.h>`),
  Linkage-Makros (`Q9K_API`, `Q9K_PRIVATE`) und Wahrheitswerte (`Q9K_FALSE`, `Q9K_TRUE`).
- `q9k_errno.h`: gemeinsame Q9-System-Kernel-Fehlercodes (`Q9K_ERR_*`). Kern-Fehlercodes für
  Module, Speicher und Prozesse sind über 68k, x86 und ARM64 identisch;
  `kernel_x86/q9x86_errno.h` leitet `Q9_ERR_*` auf `q9k_errno.h` weiter, und `q9k_arena.h`
  leitet seine Rückgabecodes daraus ab.
- `q9k_endian.h` / `q9k_endian.c`: alignment- und byte-order-unabhängige 16- und 32-Bit-Lese- und
  Schreibhelfer für Big-Endian und Little-Endian (`q9k_read_u16_be`, `q9k_read_u16_le`,
  `q9k_read_u32_be`, `q9k_read_u32_le`, `q9k_write_u16_be`, `q9k_write_u16_le`,
  `q9k_write_u32_be`, `q9k_write_u32_le`).
- `q9k_modcheck.h` / `q9k_modcheck.c`: Integritätsprüfungen für Q9-System-Module:
  - 24-Bit-Modul-CRC (Polynom `0x800063`, Startwert `0xFFFFFF`, gültiger Rest `0x800FE3`):
    `q9k_crc24_update`, `q9k_crc24_check`, `q9k_crc24_check_word`, `q9k_crc24_store`,
    `q9k_crc24_store_word`.
  - 16-Bit-Kopfparität (XOR aller Kopfwörter ergibt `0xFFFF`):
    `q9k_header_parity_ok_be16`, `q9k_header_parity_ok_le16`,
    `q9k_header_parity_set_be16`, `q9k_header_parity_set_le16`.
- `q9k_string.h` / `q9k_string.c`: Freestanding byteweise Speicher-/String-Primitive und
  Q9-System-Modulnamen-Helfer:
  - Speicher- und String-Operationen: `q9k_memcpy`, `q9k_memmove`, `q9k_memset`, `q9k_memcmp`,
    `q9k_strlen`, `q9k_strnlen`, `q9k_strcmp`, `q9k_strncmp`, `q9k_strncpy`.
  - ASCII-Case-Folding und Modulnamen-Vergleich: `q9k_tolower_ascii`, `q9k_strcasecmp_ascii`,
    `q9k_strncasecmp_ascii`, `q9k_is_modname_char`, `q9k_modname_eq_nul`,
    `q9k_modname_eq_highbit`.
  - Optionale freestanding Standard-C-Wrapper (`memset`, `memcpy`, `memcmp`, `strlen`),
    aktivierbar über `Q9K_PROVIDE_LIBC_STRING` beim Kompilieren von `q9k_string.c` (mit
    `-fno-builtin`), sowie optionales `memmove` über `Q9K_PROVIDE_LIBC_MEMMOVE`.
- `q9k_arena.h` / `q9k_arena.c`: Portabler Systemspeicher-Arena-Allokator (`Q9K_Arena`,
  16-Byte-Granularität, adress-sortierte Freiliste, Top-Down-Allokation, Nachbar-Coalescing,
  Überlauf- und Überlappungsprüfungen):
  - `q9k_arena_round_up`, `q9k_arena_init`, `q9k_arena_add_region`, `q9k_arena_alloc`,
    `q9k_arena_free`, `q9k_arena_largest_free`.
  - Fehlercodes entsprechen der Q9-System-Schnittstelle (`Q9K_ARENA_OK`, `Q9K_ARENA_ERR_MEMFUL`,
    `Q9K_ARENA_ERR_BPADDR`, `Q9K_ARENA_ERR_PARAM`).
- `q9k_module.h` / `q9k_module.c`: Bereichsgeprüfte Little-Endian-Q9-System-Modulvalidierung
  und Initialdaten-Relokation (`Q9K_ModuleInfo`, `q9k_module_validate`, `q9k_module_entry`,
  `q9k_module_requires_relocation`, `q9k_module_init_data`, `q9k_module_name`), gemeinsam
  genutzt von `kernel_x86` und `kernel_arm64` (konfigurierbares Sync-Wort über
  `Q9K_MODULE_SYNC` / `Q9X_MODULE_SYNC`).
- `q9k_initmod.h` / `q9k_initmod.c`: Parser für das Little-Endian-Q9-System-`"init"`-Modul
  (`Q9K_InitConfig`, `q9k_initmod_parse`), gemeinsam genutzt von `kernel_x86` und
  `kernel_arm64`.
- `q9k_moddir.h` / `q9k_moddir.c`: Portables Modulverzeichnis (`Q9K_ModDir`, Speicherscan,
  hierarchische Unterverzeichnisse, case-insensitive Suche nach Name/Typ, Revisions-Ersetzung,
  Link-Zähler und Gruppen-Speicherfreigabe), gemeinsam genutzt von `kernel_x86` und
  `kernel_arm64`.
- `q9k_ringbuf.h` / `q9k_ringbuf.c`: Record-orientierter Ringpuffer (`Q9K_RingBuf`, variable
  Record-Längen, Overwrite-/Halt-Modus, optionaler Lost-Marker-Formatter, laufende Zähler),
  genutzt von `kernel_68k` (`q9m68k_ringbuf.c`) und für alle Kernel verfügbar.
- `q9k_date.h` / `q9k_date.c`: Kalender- und Julian-Tag-Arithmetik (`q9k_date_is_leap_year`,
  `q9k_date_days_in_month`, `q9k_date_is_valid`, `q9k_date_to_julian`, `q9k_date_from_julian`,
  `q9k_date_weekday`, `q9k_date_pack_julian`, `q9k_date_unpack_gregor`), genutzt von
  `kernel_68k` (`q9m68k_date.c`) und für alle Kernel verfügbar.
- `q9k_bitmap.h` / `q9k_bitmap.c`: MSB-first Q9-System-Bitmap-Allokator (`q9k_bitmap_mask`,
  `q9k_bitmap_test`, `q9k_bitmap_allocate`, `q9k_bitmap_deallocate`, `q9k_bitmap_search` für
  `Q$SchBit` / `Q$AllBit` / `Q$DelBit`), genutzt von `kernel_68k` (`q9m68k_bitmap.c`) und für
  alle Kernel verfügbar.
- `q9k_fmt.h` / `q9k_fmt.c`: minimaler freestanding `printf`-Formatierer (`q9k_vformat`,
  `q9k_format`, `q9k_vsnprintf`, `q9k_snprintf`) mit nativer Wortbreite sowie Überlauf- und
  `NULL`-Schutz; `kernel_x86/q9x86_fmt.{h,c}` leitet `Q9X_PutcFn` und `Q9X_VFormat` darauf weiter.
- `q9k_time.h` / `q9k_time.c`: Q9-System-Intervall- und `Q$Sleep`-Tick-Dekodierung
  (`q9k_time_interval_to_ticks_floor`, `q9k_time_interval_to_ticks_ceil`, `q9k_sleep_ticks`),
  rechnet Bit-31-`1/256`-Sekunden-Intervalle überlauffrei in 32-Bit mit Sättigung um; gemeinsam
  genutzt von `kernel_68k` (`q9m68k_alarm.c`, `q9m68k_procsleep.c`), `kernel_x86`
  (`q9x86_alarm.c`, `q9x86_svc.c`) und `kernel_arm64` (`sleep.h`).
- `q9k_sched.h` / `q9k_sched.c`: Q9-System-Prioritäts-/Alterungspolitik (`q9k_sched_eligible`,
  `q9k_sched_age_step`) sowie zirkuläre intrusive doppelt verkettete Queue (`Q9K_QLink`,
  `q9k_qlink_init`, `q9k_qlink_empty`, `q9k_qlink_remove`, `q9k_qlink_insert_before`,
  `q9k_qlink_push_tail`); gemeinsam genutzt von `kernel_68k` (`q9m68k_sched.c`), `kernel_x86`
  (`q9x86_proc.h`, `q9x86_sched.c`) und `kernel_arm64` (`scheduler.h`).
- `q9k_event.h` / `q9k_event.c`: Q9-System-Event-Arithmetik, Bereichs- und Namenshelfer
  (`q9k_event_sign_extend16`, `q9k_event_add_sat`, `q9k_event_in_range`,
  `q9k_event_is_name_char`, `q9k_event_name_len`, `q9k_event_name_eq_cs`,
  `q9k_event_name_eq_ci`); gemeinsam genutzt von `kernel_68k` (`q9m68k_event.c`) und
  `kernel_x86` (`q9x86_event.c`).
- `q9k_sig.h` / `q9k_sig.c`: Q9-System-Signal-Klassifizierung (`q9k_sig_is_kill`,
  `q9k_sig_is_wakeup`, `q9k_sig_is_system`, `q9k_sig_is_maskable`), `Q$SigMask`-Stufenarithmetik
  (`q9k_sig_mask_step`), Reservierungspolitik für Systemsignale (`q9k_sig_can_enqueue`) und
  portabler Signal-FIFO-Ringpuffer (`Q9K_SigQueue`); gemeinsam genutzt von `kernel_68k`
  (`q9m68k_procsleep.c`), `kernel_x86` (`q9x86_task.c`) und `kernel_arm64`
  (`process_signals.h`).
- `q9k_sema.h` / `q9k_sema.c`: Q9-System-Semaphor-Zustands-/Zähltransitionen
  (`q9k_sema_qlen_inc`, `q9k_sema_qlen_dec`, `q9k_sema_try_acquire`, `q9k_sema_acquire_step`,
  `q9k_sema_release_step`, `q9k_sema_abort_wait`) sowie portabler `Q9K_QLink`-Semaphor
  (`Q9K_Sema`); gemeinsam genutzt von `kernel_68k` (`q9m68k_sema.c`) und `kernel_x86`
  (`q9x86_sema.c`).
- `q9k_alarm.h` / `q9k_alarm.c`: Q9-System-Alarm-Countdown, wrap-sicherer Deadline-Vergleich
  und Absolutzeit-in-Ticks-Arithmetik (`q9k_alarm_deadline_due`, `q9k_alarm_abs_due`,
  `q9k_alarm_tick_step`, `q9k_alarm_abs_to_ticks`); gemeinsam genutzt von `kernel_68k`
  (`q9m68k_alarm.c`) und `kernel_x86` (`q9x86_alarm.c`).
- `q9k_trace.h` / `q9k_trace.c`: portables 12-Byte-Big-Endian-Service-Trace-Format,
  Ereignisfilter (`Q9K_TraceFilter` / `q9k_trace_should_log`), Kontrollsatz-Builder (`LOST`,
  `PROCINFO`, `TIMEBASE`) sowie `Q9K_RingBufLostFmt`-Callback (`q9k_trace_lost_formatter`);
  genutzt von `kernel_68k` (`q9m68k_trace.c`), bereit für `kernel_x86` / `kernel_arm64`.
- `q9k_irqtab.h` / `q9k_irqtab.c`: zielunabhängige, prioritätsgeordnete IRQ-Polling-Tabelle
  (`Q$Irq`-Semantik: `Q9K_IrqTable`, `q9k_irqtab_init`, `q9k_irqtab_add`, `q9k_irqtab_remove`,
  `q9k_irqtab_count`, `q9k_irqtab_find`, `q9k_irqtab_dispatch`) mit exklusiver Priorität 0,
  eindeutiger Priorität 1, stabiler FIFO-Reihenfolge bei gleicher Priorität, kompaktem Nachrücken
  und Stopp beim ersten Claimer; genutzt von `kernel_x86` (`q9x86_irqtab.c`), bereit für
  `kernel_68k` / `kernel_arm64`.
- `q9k_lock.h` / `q9k_lock.c`: zielunabhängige Q9-System-Kernel-Lock-Zustandsmaschine
  (`Q$Crlk` / `Q$Acqlk` / `Q$Caqlk` / `Q$Rellk` / `Q$Waitlk` / `Q$Ddlk`): zustandslose
  Owner-Übergangs-, Waiter-Prioritäts- und Zykluserkennungs-Helfer (`q9k_lock_try_owner`,
  `q9k_lock_waiter_precedes`, `q9k_lock_check_deadlock`) sowie portables `Q9K_QLink`-Lock
  (`Q9K_Lock`, `Q9K_LockWaiter`, `q9k_lock_init`, `q9k_lock_try_acquire`,
  `q9k_lock_acquire_or_enqueue`, `q9k_lock_release`, `q9k_lock_handoff`,
  `q9k_lock_remove_waiter`); genutzt von `kernel_x86` (`q9x86_lock.c`), bereit für
  `kernel_68k` / `kernel_arm64`.
- `q9k_proc.h` / `q9k_proc.c`: zielunabhängige Prozesszustände (`Q9K_PROC_*`), wrap-sicherer
  16-Bit-PID-Allokator (`Q9K_PidAlloc`, `q9k_pid_alloc_init`, `q9k_proc_next_pid`,
  `q9k_proc_pid_valid`), Zustands-, Wait- und Privilegien-Helfer (`q9k_proc_is_live`,
  `q9k_proc_can_wait`, `q9k_proc_state_name`, `q9k_proc_is_child_match`,
  `q9k_proc_is_superuser`, `q9k_proc_can_control`, `q9k_proc_exit_trap_status`) sowie
  Prozess-Speicherblockliste (`Q9K_ProcMemBlock`, `q9k_proc_mem_add`, `q9k_proc_mem_remove`);
  genutzt von `kernel_x86` (`q9x86_proc.{h,c}`), bereit für `kernel_68k` / `kernel_arm64`.

## Linkage-Modi und Einbindung der drei Kernel

Die drei Q9-OS-Kernel nutzen sehr unterschiedliche Toolchains und Build-Verfahren. `q9k_base.h`
unterstützt beide Modelle aus derselben Implementierung ohne Code-Duplikation:

1. **Externe Linkage (Standard):**
   Jede `q9k_*.c`-Datei wird einmal kompiliert und mit dem Kernel gelinkt.
   - `kernel_68k`: `build.sh` kopiert `q9k_*.h` und `q9k_*.c` ins Build-Verzeichnis, setzt
     `-dQ9K_NO_STDINT` für den 68k-Cross-Compiler und linkt `q9k_endian`, `q9k_modcheck`,
     `q9k_string`, `q9k_arena`, `q9k_ringbuf`, `q9k_date` sowie `q9k_bitmap` am Ende von `CFILES`.
     `q9m68k_modcheck.c`, `q9m68k_moddir.c`, `q9m68k_modsearch.c`, `q9m68k_ringbuf.c`,
     `q9m68k_date.c` und `q9m68k_bitmap.c` delegieren an `kernel_common`; die festen 68k-Systemglobalen-Layouts
     (`Q9_D_ARENA` bei `$03FC`, `Q9_D_MODDIR` bei `$03C`) bleiben aus ABI-Gründen unverändert.
   - `kernel_x86`: `q9x86_errno.h`, `q9x86_arena.h`, `q9x86_module.h`, `q9x86_initmod.h`,
     `q9x86_moddir.h` und `q9x86_fmt.h` leiten `Q9_ERR_*`, `Q9X_Arena*`, `Q9X_Module*`,
     `Q9X_Init*`, `Q9X_ModDir*` und `Q9X_VFormat` an `kernel_common` weiter; `build.sh` linkt
     `q9k_endian.c`, `q9k_modcheck.c`, `q9k_string.c` zusammen mit den
     Wrapper-Übersetzungseinheiten.
   - `kernel_arm64`: `build.sh` kompiliert und linkt alle gemeinsamen C-Module (`q9k_endian.c`,
     `q9k_modcheck.c`, `q9k_string.c` mit `-DQ9K_PROVIDE_LIBC_STRING`, `q9k_arena.c`,
     `q9k_module.c`, `q9k_initmod.c`, `q9k_moddir.c`) direkt aus `kernel_common` — in
     `kernel_arm64/build.sh` verbleibt **keine einzige** `kernel_x86/*.c`-Quelldatei mehr.
2. **Header-only-Modus (`Q9K_HEADER_ONLY`):**
   Wird `Q9K_HEADER_ONLY` vor dem Einbinden eines `q9k_*.h`-Headers definiert, werden alle
   `q9k_`-Funktionen zu `static inline` und der Header zieht die zugehörige `q9k_*.c`-Datei ein.
   - `kernel_68k`-Host-Tests (`tests/run_hosttests.sh`): übergeben `-DQ9K_HEADER_ONLY` und
     `-I../kernel_common`, sodass jede einzelne Host-Testdatei ohne zusätzliche Link-Objekte baut.
   - `kernel_x86`: `q9x86_modfix.c`, `q9x86_info.c`, `q9x86_load.c` und `q9x86_string.c` nutzen
     `Q9K_HEADER_ONLY`, sodass externe Aufrufer autark bleiben.
   - `kernel_arm64`: `module_bytes.h` und `module_format.h` aktivieren `Q9K_HEADER_ONLY` beim
     eigenständigen Einbinden und passen damit nahtlos sowohl in den ARM64-Kernel-Build als auch
     in alle Host-/QEMU-Tests.

## Host-Tests ausführen

```sh
sh kernel/kernel_common/tests/run_tests.sh
```

Das Testskript kompiliert und startet `tests/test_q9k_modcheck.c`, `tests/test_q9k_string.c`,
`tests/test_q9k_arena.c`, `tests/test_q9k_errno.c`, `tests/test_q9k_module.c`,
`tests/test_q9k_moddir.c`, `tests/test_q9k_ringbuf.c`, `tests/test_q9k_date.c`,
`tests/test_q9k_bitmap.c`, `tests/test_q9k_fmt.c`, `tests/test_q9k_time.c`,
`tests/test_q9k_sched.c`, `tests/test_q9k_event.c`, `tests/test_q9k_sig.c`,
`tests/test_q9k_sema.c`, `tests/test_q9k_alarm.c`, `tests/test_q9k_trace.c`,
`tests/test_q9k_irqtab.c`, `tests/test_q9k_lock.c` und `tests/test_q9k_proc.c` mit
`-Wall -Wextra -Werror -pedantic` in jeweils sechs Konfigurationen: C89 und C11, mit externer
Linkage, `Q9K_HEADER_ONLY` und `Q9K_NO_STDINT`.
