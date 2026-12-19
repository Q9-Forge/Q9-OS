#pragma once

/* Shared outbound SSH client. Host fingerprints use OpenSSH's SHA256: form.
 * The caller supplies the socket callbacks through the shared Q9 socket API. */
int q9_ssh_client(const char *args,unsigned length);

int q9_ssh_identity(int generate);
