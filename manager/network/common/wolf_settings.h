#pragma once
#define SINGLE_THREADED
#define NO_FILESYSTEM
#define NO_DEV_RANDOM
#define CUSTOM_RAND_GENERATE_SEED q9_seed
extern int q9_seed(unsigned char *,unsigned int);
#define NO_WRITEV
#define WOLFSSL_USER_IO
#define WOLFSSL_SMALL_STACK
#define WOLFSSL_SP_MATH_ALL
#define WOLFSSL_SP_SMALL
#define WOLFSSL_SP_NO_ASM
#define NO_DH
#define NO_DSA
#define NO_MD4
#define NO_MD5
#define NO_DES3
#define NO_RC4
#define HAVE_ECC
#define ECC_TIMING_RESISTANT
#define HAVE_AESGCM
#define WOLFSSL_AES_COUNTER
#define WOLFSSL_AES_DIRECT
#define WOLFSSL_SHA512
#define WOLFSSL_SHA384
#define WOLFSSL_PUBLIC_MP
#define WOLFSSL_KEY_GEN
#define WOLFSSL_NO_ASYNC_THREADING
#define WOLFSSL_GENERAL_ALIGNMENT 4
#define SIZEOF_LONG_LONG 8
