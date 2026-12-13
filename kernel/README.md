# Q9 kernel

[Deutsch](README_de.md)

All four modern ports compile [core/sources.txt](core/sources.txt). Put portable
policy in [core/](core/README.md), including module validation, memory allocation
and shared services. Each pair of ports shares its process and syscall implementation.

| Calling convention | Kernel implementation | CPU and board support |
|---|---|---|
| 32-bit parameter blocks | [paramblock/](paramblock/sources.txt) | [x86](ports/x86/README.md) and [ESP32](ports/esp32/README.md) |
| 64-bit native registers | [native/](native/) | [ARM64](ports/arm64/README.md) and [RV64](ports/riscv64/README.md) |

Keep startup, trap entry, CPU context and board initialization under `ports/`.
The [68K kernel](kernel_68k/README.md) retains its own implementation.
Host-side module builders live in [tools/q9build](../tools/q9build/).
User programs use [lib/q9rt](../lib/q9rt/README.md).

[Kernel architecture](docs/kernel_architecture.md) describes the internal interfaces.
Run the shared checks from the repository root.

```sh
sh kernel/tests/run_services.sh
python3 kernel/tests/module_format_test.py
sh kernel/ports/x86/tests/build_host_tests.sh
```

## Rules

- The code is written on its own. It does not equal any other kernel and does not come from one.
- Comments and documents speak of the Q9-System. Names of services and errors: `Q$Name` /
  `QErr$Name` in text, `Q9_SVC_…`, `Q9_IO_…`, `Q9_ERR_…` in code; the numbers are fixed by the
  Q9 interface so that existing programs run.
