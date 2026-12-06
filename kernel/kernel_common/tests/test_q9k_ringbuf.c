/*-------------------------------------------------------------------------------------------------
 * File:         test_q9k_ringbuf.c
 *
 * Description:  Host test of kernel_common/q9k_ringbuf: init/clear/queries, write/read roundtrip,
 *               circular wrap-around, partial-buffer read stopping on record boundary, halt mode
 *               drop counting, overwrite mode with and without lost-record marker formatter, and
 *               NULL/zero/oversized argument checks.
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

#include "q9k_ringbuf.h"
#include "q9k_string.h"

static unsigned int g_checks;
static unsigned int g_failures;

/*-------------------------------------------------------------------------------------------------
 * Function:     check
 * Description:  Counts one check and reports a failing one.
 * Parameter:    int condition                    non-zero if the check passed
 *               const char *what                 description
 *               int line                         source line
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void check(int condition, const char *what, int line)
{
    ++g_checks;
    if (!condition) {
        ++g_failures;
        printf("FAIL line %d: %s\n", line, what);
    }
}

#define CHECK(cond) check((cond) ? 1 : 0, #cond, __LINE__)

/*-------------------------------------------------------------------------------------------------
 * Function:     fmt_lost_marker
 * Description:  Test lost-record marker formatter: 4-byte record {0xFF, 4, hi, lo}.
 * Parameter:    uint8_t *out                     output buffer
 *               uint32_t lost_count              dropped record count
 *               void *ctx                        unused
 * Return:       uint32_t                         marker length (4 bytes)
 *-------------------------------------------------------------------------------------------------
 */
static uint32_t fmt_lost_marker(uint8_t *out, uint32_t lost_count, void *ctx)
{
    (void)ctx;
    out[0] = 0xFFU;
    out[1] = 4U;
    out[2] = (uint8_t)(lost_count >> 8);
    out[3] = (uint8_t)(lost_count & 0xFFU);
    return 4U;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_basic_and_wrap
 * Description:  Tests init, queries, write/read, record-boundary partial reads, wrap-around and
 *               clear semantics.
 * Parameter:    void                             no parameter
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void test_basic_and_wrap(void)
{
    uint8_t mem[16];
    uint8_t out[16];
    uint8_t r1[6] = { 0x01U, 6U, 0x11U, 0x12U, 0x13U, 0x14U };
    uint8_t r2[6] = { 0x02U, 6U, 0x21U, 0x22U, 0x23U, 0x24U };
    uint8_t r3[8] = { 0x03U, 8U, 0x31U, 0x32U, 0x33U, 0x34U, 0x35U, 0x36U };
    Q9K_RingBuf rb;
    uint32_t lost = 99U;

    q9k_ringbuf_init(&rb, mem, sizeof(mem), 2U, "trace", Q9K_RB_MODE_OVERWRITE);
    CHECK(q9k_ringbuf_capacity(&rb) == 16U);
    CHECK(q9k_ringbuf_used(&rb) == 0U && q9k_ringbuf_free(&rb) == 16U);
    CHECK(rb.id == 2U && q9k_strcmp(rb.name, "trace") == 0);

    /* NULL / zero / oversized guards. */
    CHECK(q9k_ringbuf_write(NULL, r1, sizeof(r1)) == Q9K_FALSE);
    CHECK(q9k_ringbuf_write(&rb, NULL, sizeof(r1)) == Q9K_FALSE);
    CHECK(q9k_ringbuf_write(&rb, r1, 0U) == Q9K_FALSE);
    CHECK(q9k_ringbuf_write(&rb, r1, 20U) == Q9K_FALSE);
    CHECK(q9k_ringbuf_read(NULL, out, sizeof(out), &lost) == 0U);
    CHECK(q9k_ringbuf_read(&rb, NULL, sizeof(out), &lost) == 0U && lost == 0U);
    CHECK(q9k_ringbuf_read(&rb, out, 0U, &lost) == 0U);
    CHECK(q9k_ringbuf_used(NULL) == 0U && q9k_ringbuf_free(NULL) == 0U);
    CHECK(q9k_ringbuf_capacity(NULL) == 0U);

    /* Write two 6-byte records (12 used), read only 8 bytes -> gets exactly 1st record (6). */
    CHECK(q9k_ringbuf_write(&rb, r1, sizeof(r1)) == Q9K_TRUE);
    CHECK(q9k_ringbuf_write(&rb, r2, sizeof(r2)) == Q9K_TRUE);
    CHECK(q9k_ringbuf_used(&rb) == 12U && q9k_ringbuf_free(&rb) == 4U);
    CHECK(q9k_ringbuf_read(&rb, out, 8U, &lost) == 6U);
    CHECK(q9k_memcmp(out, r1, 6U) == 0 && lost == 0U);
    CHECK(q9k_ringbuf_used(&rb) == 6U && q9k_ringbuf_free(&rb) == 10U);

    /* Write 8-byte record -> wraps around end of 16-byte buffer (write_off 12 -> 4). */
    CHECK(q9k_ringbuf_write(&rb, r3, sizeof(r3)) == Q9K_TRUE);
    CHECK(q9k_ringbuf_used(&rb) == 14U && rb.write_off == 4U);
    CHECK(q9k_ringbuf_read(&rb, out, sizeof(out), &lost) == 14U);
    CHECK(q9k_memcmp(out, r2, 6U) == 0 && q9k_memcmp(out + 6U, r3, 8U) == 0);
    CHECK(q9k_ringbuf_used(&rb) == 0U && rb.written_count == 3U);

    /* Clear empties buffered data but keeps running counters. */
    CHECK(q9k_ringbuf_write(&rb, r1, sizeof(r1)) == Q9K_TRUE);
    q9k_ringbuf_clear(&rb);
    CHECK(q9k_ringbuf_used(&rb) == 0U && rb.written_count == 4U);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     test_halt_and_overwrite
 * Description:  Tests halt mode drop behavior and overwrite mode with/without lost marker.
 * Parameter:    void                             no parameter
 * Return:       void                             nothing
 *-------------------------------------------------------------------------------------------------
 */
static void test_halt_and_overwrite(void)
{
    uint8_t mem[16];
    uint8_t out[16];
    uint8_t ra[6] = { 0x10U, 6U, 'A', 'A', 'A', 'A' };
    uint8_t rb_rec[6] = { 0x20U, 6U, 'B', 'B', 'B', 'B' };
    uint8_t rc[6] = { 0x30U, 6U, 'C', 'C', 'C', 'C' };
    Q9K_RingBuf rb;
    uint32_t lost = 0U;

    /* Halt mode: third 6-byte record does not fit in 16 bytes -> dropped, oldest kept. */
    q9k_ringbuf_init(&rb, mem, sizeof(mem), 0U, "halt", Q9K_RB_MODE_HALT);
    CHECK(q9k_ringbuf_write(&rb, ra, 6U) == Q9K_TRUE);
    CHECK(q9k_ringbuf_write(&rb, rb_rec, 6U) == Q9K_TRUE);
    CHECK(q9k_ringbuf_write(&rb, rc, 6U) == Q9K_FALSE);
    CHECK(rb.lost_count == 1U && rb.written_count == 2U);
    CHECK(q9k_ringbuf_read(&rb, out, sizeof(out), &lost) == 12U);
    CHECK(lost == 1U && q9k_memcmp(out, ra, 6U) == 0 && q9k_memcmp(out + 6U, rb_rec, 6U) == 0);

    /* Overwrite mode without formatter: ra is dropped, rb_rec + rc survive. */
    q9k_ringbuf_init(&rb, mem, sizeof(mem), 0U, "over", Q9K_RB_MODE_OVERWRITE);
    CHECK(q9k_ringbuf_write(&rb, ra, 6U) == Q9K_TRUE);
    CHECK(q9k_ringbuf_write(&rb, rb_rec, 6U) == Q9K_TRUE);
    CHECK(q9k_ringbuf_write(&rb, rc, 6U) == Q9K_TRUE);
    CHECK(rb.lost_count == 1U && rb.written_count == 3U);
    CHECK(q9k_ringbuf_read(&rb, out, sizeof(out), &lost) == 12U);
    CHECK(lost == 1U && q9k_memcmp(out, rb_rec, 6U) == 0 && q9k_memcmp(out + 6U, rc, 6U) == 0);

    /* Overwrite mode with 4-byte lost marker: 4 + 6 + 6 = 16 fits -> marker(1), rb_rec, rc. */
    q9k_ringbuf_init(&rb, mem, sizeof(mem), 0U, "mark", Q9K_RB_MODE_OVERWRITE);
    q9k_ringbuf_set_lost_formatter(&rb, fmt_lost_marker, NULL);
    CHECK(q9k_ringbuf_write(&rb, ra, 6U) == Q9K_TRUE);
    CHECK(q9k_ringbuf_write(&rb, rb_rec, 6U) == Q9K_TRUE);
    CHECK(q9k_ringbuf_write(&rb, rc, 6U) == Q9K_TRUE);
    CHECK(rb.lost_count == 1U && q9k_ringbuf_used(&rb) == 16U);
    CHECK(q9k_ringbuf_read(&rb, out, sizeof(out), &lost) == 16U);
    CHECK(out[0] == 0xFFU && out[1] == 4U && out[2] == 0U && out[3] == 1U);
    CHECK(q9k_memcmp(out + 4U, rb_rec, 6U) == 0 && q9k_memcmp(out + 10U, rc, 6U) == 0);
}

/*-------------------------------------------------------------------------------------------------
 * Function:     main
 * Description:  Runs every test group.
 * Parameter:    void                             no parameter
 * Return:       int                              0 if every check passed, else 1
 *-------------------------------------------------------------------------------------------------
 */
int main(void)
{
    test_basic_and_wrap();
    test_halt_and_overwrite();
    printf("kernel_common ringbuf (%s): %u/%u checks passed\n",
           Q9K_MODE_HEADER_ONLY ? "header-only" : "external", g_checks - g_failures, g_checks);
    return g_failures == 0U ? 0 : 1;
}
