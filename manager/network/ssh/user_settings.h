#pragma once
#include "../common/wolf_settings.h"
#define WOLFCRYPT_ONLY
#ifndef Q9_WOLFSSH_CLIENT
#define NO_WOLFSSH_CLIENT
#endif
#define WOLFSSH_USER_IO
#define WOLFSSH_TERM
#define NO_TERMIOS
#define NO_WOLFSSH_DIR
#define NO_RSA
#define NO_PWDBASED
#define NO_SHA
#define NO_WOLFSSH_SHA1
#define NO_WOLFSSH_RSA
#define NO_WOLFSSH_DH
#define NO_ASN_TIME
#define WOLFSSL_WOLFSSH
/* Ed25519 user keys (ssh-ed25519) next to ECDSA P-256. The small variant
 * keeps the field arithmetic compact. */
#define HAVE_ED25519
#define ED25519_SMALL
#define WOLFSSL_ED25519_STREAMING_VERIFY
#if defined(Q9_NATIVE_SSH) || defined(__Q9_X86__)
#define WOLFSSL_NO_ASSERT_H
#define SIZEOF_LONG __SIZEOF_LONG__
#define WOLFSSL_NO_SOCK
#define NO_STDIO_FILESYSTEM
#define NO_CRYPT_BENCHMARK
#define WOLFSSL_USER_LOG
char *strtok_r(char *, const char *, char **);
int strcasecmp(const char *, const char *);
#endif
