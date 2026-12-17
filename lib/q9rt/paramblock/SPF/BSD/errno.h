#pragma once
#include "q9errno.h"
extern int errno;
#define EAGAIN Q9_ERR_EAGAIN
#define EWOULDBLOCK EAGAIN
#define EBADF Q9_ERR_BPNUM
#define EINVAL Q9_ERR_PARAM
#define ENETDOWN Q9_ERR_NOTRDY
#define ENOBUFS Q9_ERR_FULL
