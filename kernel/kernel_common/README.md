# kernel_common

German version: [README_de.md](README_de.md)

CPU-independent kernel building blocks shared by `kernel_68k`, `kernel_x86` and `kernel_arm64`.
All sources are plain C89/C11 with fixed-width types (`uint8_t`, `uint16_t`, `uint32_t`, `size_t`)
and byte-wise memory access, so they compile and run identically on big-endian 68k and
little-endian x86/ARM64 targets as well as on 64-bit host test builds.

## Naming Convention

All files, macros and functions in this directory use the `q9k_` / `Q9K_` prefix:

- `q9k_base.h`: fixed-width types (with `Q9K_NO_STDINT` fallback for compilers without `<stdint.h>`),
  linkage mode macros (`Q9K_API`, `Q9K_PRIVATE`) and boolean constants (`Q9K_FALSE`, `Q9K_TRUE`).
- `q9k_errno.h`: shared Q9-System kernel error codes (`Q9K_ERR_*`). Core module, memory and
  process codes are identical across 68k, x86 and ARM64; `kernel_x86/q9x86_errno.h` forwards
  `Q9_ERR_*` to `q9k_errno.h`, and `q9k_arena.h` derives its return codes from it.
- `q9k_endian.h` / `q9k_endian.c`: alignment- and byte-order-independent 16- and 32-bit
  big-endian and little-endian readers and writers (`q9k_read_u16_be`, `q9k_read_u16_le`,
  `q9k_read_u32_be`, `q9k_read_u32_le`, `q9k_write_u16_be`, `q9k_write_u16_le`,
  `q9k_write_u32_be`, `q9k_write_u32_le`).
- `q9k_modcheck.h` / `q9k_modcheck.c`: Q9-System module integrity primitives:
  - 24-bit module CRC (polynomial `0x800063`, start `0xFFFFFF`, valid residue `0x800FE3`):
    `q9k_crc24_update`, `q9k_crc24_check`, `q9k_crc24_check_word`, `q9k_crc24_store`,
    `q9k_crc24_store_word`.
  - 16-bit header parity (XOR of all header words equals `0xFFFF`):
    `q9k_header_parity_ok_be16`, `q9k_header_parity_ok_le16`,
    `q9k_header_parity_set_be16`, `q9k_header_parity_set_le16`.
- `q9k_string.h` / `q9k_string.c`: freestanding byte-wise memory/string primitives and
  Q9-System module name helpers:
  - Memory and string operations: `q9k_memcpy`, `q9k_memmove`, `q9k_memset`, `q9k_memcmp`,
    `q9k_strlen`, `q9k_strnlen`, `q9k_strcmp`, `q9k_strncmp`, `q9k_strncpy`.
  - ASCII case folding and module name matching: `q9k_tolower_ascii`, `q9k_strcasecmp_ascii`,
    `q9k_strncasecmp_ascii`, `q9k_is_modname_char`, `q9k_modname_eq_nul`,
    `q9k_modname_eq_highbit`.
  - Optional freestanding standard C wrappers (`memset`, `memcpy`, `memcmp`, `strlen`) enabled by
    defining `Q9K_PROVIDE_LIBC_STRING` when compiling `q9k_string.c` (with `-fno-builtin`), plus
    optional `memmove` via `Q9K_PROVIDE_LIBC_MEMMOVE`.
- `q9k_arena.h` / `q9k_arena.c`: portable system memory arena (`Q9K_Arena`, 16-byte granularity,
  address-sorted free list, top-down allocation, neighbour coalescing, overflow and overlap
  checks):
  - `q9k_arena_round_up`, `q9k_arena_init`, `q9k_arena_add_region`, `q9k_arena_alloc`,
    `q9k_arena_free`, `q9k_arena_largest_free`.
  - Error codes match the Q9-System interface (`Q9K_ARENA_OK`, `Q9K_ARENA_ERR_MEMFUL`,
    `Q9K_ARENA_ERR_BPADDR`, `Q9K_ARENA_ERR_PARAM`).
- `q9k_module.h` / `q9k_module.c`: bounds-checked little-endian Q9-System module header
  validator and initialized-data relocation (`Q9K_ModuleInfo`, `q9k_module_validate`,
  `q9k_module_entry`, `q9k_module_requires_relocation`, `q9k_module_init_data`,
  `q9k_module_name`), shared by `kernel_x86` and `kernel_arm64` (configurable sync word via
  `Q9K_MODULE_SYNC` / `Q9X_MODULE_SYNC`).
- `q9k_initmod.h` / `q9k_initmod.c`: reader for the little-endian Q9-System `"init"`
  configuration module (`Q9K_InitConfig`, `q9k_initmod_parse`), shared by `kernel_x86` and
  `kernel_arm64`.
- `q9k_moddir.h` / `q9k_moddir.c`: portable module directory (`Q9K_ModDir`, memory scan,
  hierarchical sub-directories, case-insensitive lookup by name/type, revision replacement,
  link counting and loaded group memory release), shared by `kernel_x86` and `kernel_arm64`.
- `q9k_ringbuf.h` / `q9k_ringbuf.c`: record-oriented ring buffer (`Q9K_RingBuf`, variable
  record lengths, overwrite/halt modes, optional lost-record marker formatter, running counters),
  used by `kernel_68k` (`q9m68k_ringbuf.c`) and available to all kernels.
- `q9k_date.h` / `q9k_date.c`: calendar and Julian day arithmetic (`q9k_date_is_leap_year`,
  `q9k_date_days_in_month`, `q9k_date_is_valid`, `q9k_date_to_julian`, `q9k_date_from_julian`,
  `q9k_date_weekday`, `q9k_date_pack_julian`, `q9k_date_unpack_gregor`), used by `kernel_68k`
  (`q9m68k_date.c`) and available to all kernels.
- `q9k_bitmap.h` / `q9k_bitmap.c`: MSB-first Q9-System bitmap allocator (`q9k_bitmap_mask`,
  `q9k_bitmap_test`, `q9k_bitmap_allocate`, `q9k_bitmap_deallocate`, `q9k_bitmap_search` for
  `Q$SchBit` / `Q$AllBit` / `Q$DelBit`), used by `kernel_68k` (`q9m68k_bitmap.c`) and available
  to all kernels.
- `q9k_fmt.h` / `q9k_fmt.c`: minimal freestanding printf-style formatter (`q9k_vformat`,
  `q9k_format`, `q9k_vsnprintf`, `q9k_snprintf`) with native-width arithmetic, overflow and NULL
  guards; `kernel_x86/q9x86_fmt.{h,c}` forwards `Q9X_PutcFn` and `Q9X_VFormat` to it.
- `q9k_time.h` / `q9k_time.c`: Q9-System interval and `Q$Sleep` tick decoding
  (`q9k_time_interval_to_ticks_floor`, `q9k_time_interval_to_ticks_ceil`, `q9k_sleep_ticks`),
  converting bit-31 `1/256`-second intervals with exact 32-bit overflow saturation; shared by
  `kernel_68k` (`q9m68k_alarm.c`, `q9m68k_procsleep.c`), `kernel_x86` (`q9x86_alarm.c`,
  `q9x86_svc.c`) and `kernel_arm64` (`sleep.h`).
- `q9k_sched.h` / `q9k_sched.c`: Q9-System priority/aging policy (`q9k_sched_eligible`,
  `q9k_sched_age_step`) and circular intrusive doubly linked queue (`Q9K_QLink`,
  `q9k_qlink_init`, `q9k_qlink_empty`, `q9k_qlink_remove`, `q9k_qlink_insert_before`,
  `q9k_qlink_push_tail`); shared by `kernel_68k` (`q9m68k_sched.c`), `kernel_x86`
  (`q9x86_proc.h`, `q9x86_sched.c`) and `kernel_arm64` (`scheduler.h`).
- `q9k_event.h` / `q9k_event.c`: Q9-System event arithmetic, range and name helpers
  (`q9k_event_sign_extend16`, `q9k_event_add_sat`, `q9k_event_in_range`,
  `q9k_event_is_name_char`, `q9k_event_name_len`, `q9k_event_name_eq_cs`,
  `q9k_event_name_eq_ci`); shared by `kernel_68k` (`q9m68k_event.c`) and `kernel_x86`
  (`q9x86_event.c`).
- `q9k_sig.h` / `q9k_sig.c`: Q9-System signal classification (`q9k_sig_is_kill`,
  `q9k_sig_is_wakeup`, `q9k_sig_is_system`, `q9k_sig_is_maskable`), `Q$SigMask` level step
  (`q9k_sig_mask_step`), reserved-slot admission policy (`q9k_sig_can_enqueue`) and portable
  FIFO ring buffer (`Q9K_SigQueue`); shared by `kernel_68k` (`q9m68k_procsleep.c`), `kernel_x86`
  (`q9x86_task.c`) and `kernel_arm64` (`process_signals.h`).
- `q9k_sema.h` / `q9k_sema.c`: Q9-System semaphore count/state transitions
  (`q9k_sema_qlen_inc`, `q9k_sema_qlen_dec`, `q9k_sema_try_acquire`, `q9k_sema_acquire_step`,
  `q9k_sema_release_step`, `q9k_sema_abort_wait`) and portable `Q9K_QLink`-backed `Q9K_Sema`;
  shared by `kernel_68k` (`q9m68k_sema.c`) and `kernel_x86` (`q9x86_sema.c`).
- `q9k_alarm.h` / `q9k_alarm.c`: Q9-System alarm countdown, wrap-safe deadline comparison and
  absolute time-to-ticks arithmetic (`q9k_alarm_deadline_due`, `q9k_alarm_abs_due`,
  `q9k_alarm_tick_step`, `q9k_alarm_abs_to_ticks`); shared by `kernel_68k` (`q9m68k_alarm.c`)
  and `kernel_x86` (`q9x86_alarm.c`).
- `q9k_trace.h` / `q9k_trace.c`: portable 12-byte big-endian service trace wire format, event
  filter (`Q9K_TraceFilter` / `q9k_trace_should_log`), control record builders (`LOST`,
  `PROCINFO`, `TIMEBASE`), and `Q9K_RingBufLostFmt` callback (`q9k_trace_lost_formatter`);
  used by `kernel_68k` (`q9m68k_trace.c`) and ready for `kernel_x86` / `kernel_arm64`.
- `q9k_irqtab.h` / `q9k_irqtab.c`: target-independent, priority-ordered interrupt polling table
  (`Q$Irq` semantics: `Q9K_IrqTable`, `q9k_irqtab_init`, `q9k_irqtab_add`, `q9k_irqtab_remove`,
  `q9k_irqtab_count`, `q9k_irqtab_find`, `q9k_irqtab_dispatch`), enforcing exclusive priority 0,
  single priority 1, stable FIFO ordering for equal priorities, compact removal and
  claim-on-first-match dispatch; used by `kernel_x86` (`q9x86_irqtab.c`) and ready for
  `kernel_68k` / `kernel_arm64`.
- `q9k_lock.h` / `q9k_lock.c`: target-independent Q9-System kernel lock state machine
  (`Q$Crlk` / `Q$Acqlk` / `Q$Caqlk` / `Q$Rellk` / `Q$Waitlk` / `Q$Ddlk`): pure owner-transition,
  waiter-priority and cycle-detection helpers (`q9k_lock_try_owner`, `q9k_lock_waiter_precedes`,
  `q9k_lock_check_deadlock`) plus a portable `Q9K_QLink`-backed lock (`Q9K_Lock`,
  `Q9K_LockWaiter`, `q9k_lock_init`, `q9k_lock_try_acquire`, `q9k_lock_acquire_or_enqueue`,
  `q9k_lock_release`, `q9k_lock_handoff`, `q9k_lock_remove_waiter`); used by `kernel_x86`
  (`q9x86_lock.c`) and ready for `kernel_68k` / `kernel_arm64`.
- `q9k_proc.h` / `q9k_proc.c`: target-independent process states (`Q9K_PROC_*`), wrap-safe
  16-bit PID allocator (`Q9K_PidAlloc`, `q9k_pid_alloc_init`, `q9k_proc_next_pid`,
  `q9k_proc_pid_valid`), state/wait/privilege helpers (`q9k_proc_is_live`, `q9k_proc_can_wait`,
  `q9k_proc_state_name`, `q9k_proc_is_child_match`, `q9k_proc_is_superuser`,
  `q9k_proc_can_control`, `q9k_proc_exit_trap_status`) and per-process memory block tracking
  (`Q9K_ProcMemBlock`, `q9k_proc_mem_add`, `q9k_proc_mem_remove`); used by `kernel_x86`
  (`q9x86_proc.{h,c}`) and ready for `kernel_68k` / `kernel_arm64`.

## Linkage Modes and Kernel Integration

The three Q9-OS kernels use very different toolchains and build styles. `q9k_base.h` supports
both models from a single implementation without duplicating code:

1. **External linkage (default):**
   Each `q9k_*.c` file is compiled once and linked with the kernel.
   - `kernel_68k`: `build.sh` copies `q9k_*.h` and `q9k_*.c` into its build directory, passes
     `-dQ9K_NO_STDINT` to the 68k cross compiler and links `q9k_endian`, `q9k_modcheck`,
     `q9k_string`, `q9k_arena`, `q9k_ringbuf`, `q9k_date` and `q9k_bitmap` at the end of `CFILES`.
     `q9m68k_modcheck.c`, `q9m68k_moddir.c`, `q9m68k_modsearch.c`, `q9m68k_ringbuf.c`,
     `q9m68k_date.c` and `q9m68k_bitmap.c` delegate to `kernel_common`, while keeping the fixed 68k system global
     layouts (`Q9_D_ARENA` at `$03FC`, `Q9_D_MODDIR` at `$03C`) for ABI compatibility.
   - `kernel_x86`: `q9x86_errno.h`, `q9x86_arena.h`, `q9x86_module.h`, `q9x86_initmod.h`,
     `q9x86_moddir.h` and `q9x86_fmt.h` forward `Q9_ERR_*`, `Q9X_Arena*`, `Q9X_Module*`,
     `Q9X_Init*`, `Q9X_ModDir*` and `Q9X_VFormat` to `kernel_common`; `build.sh` links
     `q9k_endian.c`, `q9k_modcheck.c`, `q9k_string.c` together with the forwarding translation
     units.
   - `kernel_arm64`: `build.sh` compiles and links all shared C modules (`q9k_endian.c`,
     `q9k_modcheck.c`, `q9k_string.c` with `-DQ9K_PROVIDE_LIBC_STRING`, `q9k_arena.c`,
     `q9k_module.c`, `q9k_initmod.c`, `q9k_moddir.c`) directly from `kernel_common` — zero
     `kernel_x86/*.c` sources remain in `kernel_arm64/build.sh`.
2. **Header-only mode (`Q9K_HEADER_ONLY`):**
   Defining `Q9K_HEADER_ONLY` before including a `q9k_*.h` header turns every `q9k_` function
   into `static inline` and pulls in the matching `q9k_*.c` implementation.
   - `kernel_68k` host tests (`tests/run_hosttests.sh`): pass `-DQ9K_HEADER_ONLY` and
     `-I../kernel_common` so every single-file host test compiles without extra link inputs.
   - `kernel_x86`: `q9x86_modfix.c`, `q9x86_info.c`, `q9x86_load.c` and `q9x86_string.c` use
     `Q9K_HEADER_ONLY` so external consumers stay self-contained.
   - `kernel_arm64`: `module_bytes.h` and `module_format.h` enable `Q9K_HEADER_ONLY` when
     included standalone, fitting cleanly into both the ARM64 kernel build and all standalone
     host/QEMU tests.

## Running Host Tests

```sh
sh kernel/kernel_common/tests/run_tests.sh
```

The test script compiles and runs `tests/test_q9k_modcheck.c`, `tests/test_q9k_string.c`,
`tests/test_q9k_arena.c`, `tests/test_q9k_errno.c`, `tests/test_q9k_module.c`,
`tests/test_q9k_moddir.c`, `tests/test_q9k_ringbuf.c`, `tests/test_q9k_date.c`,
`tests/test_q9k_bitmap.c`, `tests/test_q9k_fmt.c`, `tests/test_q9k_time.c`,
`tests/test_q9k_sched.c`, `tests/test_q9k_event.c`, `tests/test_q9k_sig.c`,
`tests/test_q9k_sema.c`, `tests/test_q9k_alarm.c`, `tests/test_q9k_trace.c`,
`tests/test_q9k_irqtab.c`, `tests/test_q9k_lock.c` and `tests/test_q9k_proc.c` with
`-Wall -Wextra -Werror -pedantic` in six configurations each: C89 and C11, with external
linkage, `Q9K_HEADER_ONLY`, and `Q9K_NO_STDINT`.
