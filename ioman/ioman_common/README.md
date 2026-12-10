# Shared I/O manager

The C implementation in this directory is compiled into both the x86 and ESP32 I/O manager modules. Port-specific module entries and kernel-call glue live under `ioman_x86/` and `ioman_esp32/`. Caller privilege is read from the shared logical frame interface in `q9_port_frame.h`; ESP32 supplies the same Q9 privilege fields in its saved-frame representation.
