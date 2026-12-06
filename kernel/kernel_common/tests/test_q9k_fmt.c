/*-------------------------------------------------------------------------------------------------
 * File:         test_q9k_fmt.c
 *
 * Description:  Host unit tests for kernel_common/q9k_fmt.{h,c}: decimal, unsigned, hex, pointer,
 *               string, char, padding, INT32_MIN, UINT32_MAX, NULL string/format/callback, and
 *               q9k_snprintf truncation boundaries (size == 0, size == 1, exact fit, too small).
 * Owner:        afoe / gud
 * Version:      0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version                                                          | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

#include <stdio.h>
#include <string.h>

#include "q9k_fmt.h"

static int g_failures = 0;
static int g_checks = 0;

static void check_int(const char *label, int got, int want)
{
    ++g_checks;
    if (got != want) {
        printf("FAIL: %s (got %d, want %d)\n", label, got, want);
        ++g_failures;
    }
}

static void check_str(const char *label, const char *got, const char *want)
{
    ++g_checks;
    if (strcmp(got, want) != 0) {
        printf("FAIL: %s (got \"%s\", want \"%s\")\n", label, got, want);
        ++g_failures;
    }
}

typedef struct capture_buf {
    char data[128];
    size_t len;
} CaptureBuf;

static void capture_putc(void *context, char c)
{
    CaptureBuf *cap = (CaptureBuf *)context;

    if (cap->len + 1U < sizeof(cap->data)) {
        cap->data[cap->len++] = c;
        cap->data[cap->len] = '\0';
    }
}

static void test_basic_specifiers(void)
{
    char buf[128];
    int n;

    n = q9k_snprintf(buf, sizeof(buf), "hello");
    check_int("plain len", n, 5);
    check_str("plain text", buf, "hello");

    n = q9k_snprintf(buf, sizeof(buf), "%d %d %d", 0, -42, 12345);
    check_int("signed len", n, 11);
    check_str("signed text", buf, "0 -42 12345");

    /* INT32_MIN (-2147483648) and UINT32_MAX (4294967295). */
    n = q9k_snprintf(buf, sizeof(buf), "%d", (int)(-2147483647 - 1));
    check_int("INT32_MIN len", n, 11);
    check_str("INT32_MIN text", buf, "-2147483648");

    n = q9k_snprintf(buf, sizeof(buf), "%u", (unsigned int)0xFFFFFFFFU);
    check_int("UINT32_MAX len", n, 10);
    check_str("UINT32_MAX text", buf, "4294967295");

    n = q9k_snprintf(buf, sizeof(buf), "%x %X %08x %4x",
                     0xbeefU, 0xBEEFU, 0x1234U, 0xabU);
    check_int("hex len", n, 23);
    check_str("hex text", buf, "beef BEEF 00001234   ab");

    n = q9k_snprintf(buf, sizeof(buf), "%5d|%05d|%-", -12, -12);
    check_int("pad negative + unknown len", n, 14);
    check_str("pad negative + unknown text", buf, "  -12|-0012|%-");

    n = q9k_snprintf(buf, sizeof(buf), "%s|%6s|%c|%%|%s",
                     "q9", "os", 'x', (const char *)NULL);
    check_int("strings/char/percent/NULL len", n, 20);
    check_str("strings/char/percent/NULL text", buf, "q9|    os|x|%|(null)");

    n = q9k_snprintf(buf, sizeof(buf), "%lu%", 7U);
    check_int("l-mod and dangling percent len", n, 1);
    check_str("l-mod and dangling percent text", buf, "7");

    /* Pointer formatting (%p): zero-padded to 2 * sizeof(void *) hex digits. */
    n = q9k_snprintf(buf, sizeof(buf), "%p", (void *)0);
    check_int("NULL pointer len", n, (int)(2U * sizeof(void *)));
    check_int("NULL pointer first char", (int)buf[0], (int)'0');
    check_int("NULL pointer last char", (int)buf[n - 1], (int)'0');
}

static void test_truncation_and_null_guards(void)
{
    char buf[16];
    CaptureBuf cap;
    int n;

    /* size == 0: buffer untouched, full length still returned. */
    memset(buf, 'Z', sizeof(buf));
    n = q9k_snprintf(buf, 0U, "abcdef");
    check_int("size 0 returns full len", n, 6);
    check_int("size 0 leaves buf[0] untouched", (int)buf[0], (int)'Z');

    /* NULL buffer with size == 0 and size > 0: safe, returns full length. */
    check_int("NULL buf size 0", q9k_snprintf(NULL, 0U, "%d-%s", 42, "ok"), 5);
    check_int("NULL buf size 8", q9k_snprintf(NULL, 8U, "%d-%s", 42, "ok"), 5);

    /* size == 1: writes only NUL, returns full length. */
    memset(buf, 'Z', sizeof(buf));
    n = q9k_snprintf(buf, 1U, "abcdef");
    check_int("size 1 returns full len", n, 6);
    check_int("size 1 writes NUL", (int)buf[0], 0);
    check_int("size 1 leaves buf[1] untouched", (int)buf[1], (int)'Z');

    /* Too small: writes size - 1 chars + NUL, returns full length. */
    memset(buf, 'Z', sizeof(buf));
    n = q9k_snprintf(buf, 4U, "abcdef");
    check_int("too small returns full len", n, 6);
    check_str("too small truncated to 3", buf, "abc");
    check_int("too small sentinel untouched", (int)buf[4], (int)'Z');

    /* Exact fit (size == len + 1): writes all chars + NUL. */
    memset(buf, 'Z', sizeof(buf));
    n = q9k_snprintf(buf, 7U, "abcdef");
    check_int("exact fit returns full len", n, 6);
    check_str("exact fit content", buf, "abcdef");
    check_int("exact fit sentinel untouched", (int)buf[7], (int)'Z');

    /* NULL format string: returns 0 and NUL-terminates non-empty buffer. */
    memset(buf, 'Z', sizeof(buf));
    n = q9k_snprintf(buf, sizeof(buf), NULL);
    check_int("NULL format returns 0", n, 0);
    check_int("NULL format writes empty string", (int)buf[0], 0);

    /* Direct callback q9k_format + NULL callback counting mode. */
    cap.len = 0U;
    cap.data[0] = '\0';
    n = q9k_format(capture_putc, &cap, "Q9-%04X", 0x9AU);
    check_int("q9k_format len", n, 7);
    check_str("q9k_format output", cap.data, "Q9-009A");

    n = q9k_format(NULL, NULL, "count=%u", 12345U);
    check_int("q9k_format NULL callback counts", n, 11);
    check_int("q9k_format NULL format returns 0", q9k_format(capture_putc, &cap, NULL), 0);
}

int main(void)
{
    test_basic_specifiers();
    test_truncation_and_null_guards();

    if (g_failures != 0) {
        printf("test_q9k_fmt: %d FAILED (%d checks)\n", g_failures, g_checks);
        return 1;
    }
    printf("test_q9k_fmt: %d checks OK\n", g_checks);
    return 0;
}
