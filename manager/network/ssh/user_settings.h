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
