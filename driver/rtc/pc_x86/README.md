# rtcpc

The x86 init module selects this supervisor system module through its
real-time clock field. Q9 reads UTC seconds from the PC clock once before
creating processes. The scheduler keeps time between calls. An empty
clock name leaves timekeeping entirely in software.

The shared 32-bit RTC interface is defined in
`kernel/paramblock/q9k_rtc.h`. The four bytes before the entry point
identify the interface. The module returns a Q9 error or zero. Read
returns seconds since 1970 through the supplied pointer. Write receives
seconds from the privileged Q$Stime call. A failed write leaves the
software time unchanged. A bad initial read logs a warning and permits
booting with the software clock.

The PC driver handles BCD and binary formats and 12- and 24-hour clocks.
It uses the same two-digit year window as setime (1970 through 2069).
It leaves firmware-specific century bytes alone. Use UTC when sharing
the RTC with Ubuntu. Setting the hardware clock changes the time other
operating systems see. Q9 does not change it just by booting.

Run the simulated CMOS tests from the repository root.

```sh
cc -std=c11 -O2 -Wall -Wextra -Werror -Iinclude -Ikernel/paramblock \
    driver/rtc/pc_x86/test_rtcpc.c -o /tmp/test_rtcpc
/tmp/test_rtcpc
```

The x86 USB test also sets a leap-day timestamp in QEMU and verifies it
after a simulated PC reset.

The x86-64 native binding in native.c wraps the same CMOS implementation.
The native RTC ABI has no error return for read or write. An invalid CMOS
read returns zero, so the calendar starts at the Unix epoch in that case.
Boot only reads the clock. The native disk profile includes rtcpc in
q9boot because the module loader restricts system modules to the boot
stream. Adding it to an existing installation requires a matching BIOS
loader. Test primary, backup and recovery with kernel/ports/x86_64/test_disk.py.
