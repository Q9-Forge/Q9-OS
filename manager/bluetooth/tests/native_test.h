#ifndef Q9_BLE_NATIVE_TEST_H
#define Q9_BLE_NATIVE_TEST_H
#ifdef Q9_BT_TEST_NATIVE
#include "q9rt.h"
#undef assert
#define assert(test) do { if (!(test)) { q9_putln(1, "FAIL " #test); q9_exit(1); } } while (0)
#define Q9_TEST_PROGRAM int q9a_program(const char *args)
#define Q9_TEST_BEGIN (void)args
#define Q9_TEST_LOG(message) q9_putln(1, message)
#else
#include <assert.h>
#include <stdio.h>
#define Q9_TEST_PROGRAM int main(void)
#define Q9_TEST_BEGIN (void)0
#define Q9_TEST_LOG(message) puts(message)
#endif
#endif
