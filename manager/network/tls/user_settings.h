#pragma once
#include "../common/wolf_settings.h"
#define NO_WOLFSSL_SERVER
#define NO_OLD_TLS
#define NO_SESSION_CACHE
#define HAVE_TLS_EXTENSIONS
#define HAVE_SUPPORTED_CURVES
#define HAVE_SNI
#define HAVE_EXTENDED_MASTER
#define WC_RSA_BLINDING
#define WC_RSA_PSS
#define HAVE_HKDF
#define WOLFSSL_TLS13
#define WOLFSSL_BASE64_ENCODE
#define WOLFSSL_NO_SOCK
#define WOLFSSL_NO_CURRDIR
#ifndef Q9_TLS_HOST_TEST
#define WOLFSSL_GMTIME
#define gmtime q9_wolf_gmtime
#define XTIME q9_tls_time
#include <time.h>
extern time_t q9_tls_time(time_t *);
#endif
#define NO_PSK
