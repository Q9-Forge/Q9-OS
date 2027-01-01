#pragma once
#include "q9errno.h"
#ifdef Q9_BSD_STATE
#include Q9_BSD_STATE
#define errno (q9_bsd_state()->error)
#else
extern int errno __attribute__((visibility("hidden"))); /* position independent, no GOT */
#endif
#define EAGAIN Q9_ERR_EAGAIN
#define EWOULDBLOCK EAGAIN
#define EBADF Q9_ERR_BPNUM
#define EINVAL Q9_ERR_PARAM
#define ENETDOWN Q9_ERR_NOTRDY
#define ENOBUFS Q9_ERR_FULL
