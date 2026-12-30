#pragma once
#include "q9driver.h"
/* Counted device transfers. A borrowed buffer is valid only during the call. */
struct q9_raw_span { uint8_t *bytes; unsigned count; };
enum { Q9_RAW_OPEN=100, Q9_RAW_CLOSE, Q9_TTY_OPEN, Q9_TTY_CLOSE,
       Q9_TTY_INPUT, Q9_TTY_OUTPUT, Q9_TTY_READY, Q9_TTY_ACCEPTS };
