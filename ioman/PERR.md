# Printing a Q9 error

Call `q9_perr(path, error)` from Q9 runtime commands. Pass path 2 for the
caller's standard error stream. The caller supplies a positive 32-bit Q9
status, with its group in the upper 16 bits and its number in the lower 16.
IOMan writes one CR-terminated line such as `Error #000:216`. Each field
uses at least three decimal digits. File, pipe and console redirection use
the same path table as ordinary line writes. A failed report returns an I/O
error to its caller.

The parameter-block ABI registers Q9_IO_PERR (168, edition 1) with the path
at byte 12 and the status at byte 16. The native ABI carries the request in
I$SetStt with Q9A_SS_PERR and a four-byte status payload. IOMan consumes
the request before invoking the file manager's ordinary write-line entry.

Q9-Tools commands can use Q9_REPORT(error, format, ...) for a context
prefix followed by the system error. Usage messages and application-specific
diagnostics can still describe the operation in their own words.
