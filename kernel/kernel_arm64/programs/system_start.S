/* System modules return to their EL1 caller; they must not issue Q$Exit. */
.section .text.start, "ax"
.global q9a_program_entry
q9a_program_entry:
#ifndef Q9A_SYSTEM_ENTRY
#define Q9A_SYSTEM_ENTRY q9a_ticker_start
#endif
    b Q9A_SYSTEM_ENTRY
