//-------------------------------------------------------------------------------------------------
// File:         ident_x86.c
//
// Description:  Standalone Q9/x86 "ident" command: inspects Q9 module headers in memory
//               ("ident -m <name>" via Q$Link/Q$UnLink) or on disk ("ident <path>"), reporting
//               module name, size, type/language, attributes/revision, edition, header parity
//               check and 24-bit Q$CRC value. Position-independent code without global variables.
// Owner:        gud / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-07| 0.10| Initial version for pure Q9 x86 image (step 3)                           | gud
//---------+-----+--------------------------------------------------------------------------+------

#include "q9rt_x86.h"
#include "q9module_x86.h"

#define IDENT_BUF_SIZE  32768U
#define MOD_HDR_SIZE    88U
#define CRC_VALID       0x00800FE3U

#pragma GCC visibility push(hidden)

static int is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static uint16_t le16(const uint8_t *p, uint32_t off)
{
    return (uint16_t)(p[off] | ((uint16_t)p[off + 1U] << 8));
}

static uint32_t le32(const uint8_t *p, uint32_t off)
{
    return (uint32_t)le16(p, off) | ((uint32_t)le16(p, off + 2U) << 16);
}

static int inspect_module(const uint8_t *mod, uint32_t avail)
{
    uint16_t sync;
    uint32_t size;
    uint32_t name_off;
    uint16_t tylan;
    uint16_t attrev;
    uint16_t edit;
    uint16_t parity_word;
    uint16_t x = 0U;
    uint32_t i;
    uint32_t crc = 0x00FFFFFFU;
    const char *mname = "<invalid>";

    if (avail < MOD_HDR_SIZE) {
        q9_putln(Q9_PATH_STDERR, "ident: image smaller than Q9 module header");
        return 1;
    }
    sync = le16(mod, 0x00U);
    if (sync != Q9_MOD_SYNC) {
        q9_putln(Q9_PATH_STDERR, "ident: bad sync word (not a Q9 module)");
        return 1;
    }
    size = le32(mod, 0x04U);
    name_off = le32(mod, 0x0CU);
    tylan = le16(mod, 0x12U);
    attrev = le16(mod, 0x14U);
    edit = le16(mod, 0x16U);
    parity_word = le16(mod, 0x56U);

    for (i = 0U; i < MOD_HDR_SIZE; i += 2U)
        x ^= le16(mod, i);

    if (name_off >= MOD_HDR_SIZE && name_off < avail)
        mname = (const char *)(mod + name_off);

    q9_puts(Q9_PATH_STDOUT, "Module:        ");
    q9_putln(Q9_PATH_STDOUT, mname);
    q9_puts(Q9_PATH_STDOUT, "Size:          ");
    q9_putu32(Q9_PATH_STDOUT, size);
    q9_putln(Q9_PATH_STDOUT, " bytes");
    q9_puts(Q9_PATH_STDOUT, "Type/Lang:     0x");
    q9_puthex8(Q9_PATH_STDOUT, (uint8_t)(tylan >> 8));
    q9_puts(Q9_PATH_STDOUT, "/0x");
    q9_puthex8(Q9_PATH_STDOUT, (uint8_t)(tylan & 0xFFU));
    q9_puts(Q9_PATH_STDOUT, "  Attr/Rev: 0x");
    q9_puthex8(Q9_PATH_STDOUT, (uint8_t)(attrev >> 8));
    q9_puts(Q9_PATH_STDOUT, "/0x");
    q9_puthex8(Q9_PATH_STDOUT, (uint8_t)(attrev & 0xFFU));
    q9_puts(Q9_PATH_STDOUT, "  Edition: ");
    q9_putu32(Q9_PATH_STDOUT, edit);
    q9_putln(Q9_PATH_STDOUT, "");
    q9_puts(Q9_PATH_STDOUT, "Header parity: ");
    q9_puts(Q9_PATH_STDOUT, (x == 0xFFFFU) ? "OK (0x" : "BAD (0x");
    q9_puthex16(Q9_PATH_STDOUT, parity_word);
    q9_putln(Q9_PATH_STDOUT, ")");

    if (size <= avail && q9_crc(mod, size, &crc) == 0) {
        crc &= 0x00FFFFFFU;
        q9_puts(Q9_PATH_STDOUT, "CRC:           0x");
        q9_puthex32(Q9_PATH_STDOUT, crc);
        q9_putln(Q9_PATH_STDOUT, (crc == CRC_VALID) ? " (CRC OK)" : " (Q$CRC)");
    }
    return (x == 0xFFFFU) ? 0 : 1;
}

int32_t q9_main(void *state, const Q9X_ForkParam *fp)
{
    uint8_t *buf = (uint8_t *)state;
    char arg1[64];
    char arg2[64];
    int mem_mode = 0;
    const char *target;

    arg1[0] = '\0';
    arg2[0] = '\0';
    if (fp != 0 && fp->params != 0 && fp->param_size > 0U) {
        uint32_t i = 0U;
        uint32_t n = 0U;
        while (i < fp->param_size && is_space(fp->params[i]))
            ++i;
        while (i < fp->param_size && fp->params[i] != '\0' && !is_space(fp->params[i]) &&
               n + 1U < sizeof(arg1))
            arg1[n++] = fp->params[i++];
        arg1[n] = '\0';
        n = 0U;
        while (i < fp->param_size && is_space(fp->params[i]))
            ++i;
        while (i < fp->param_size && fp->params[i] != '\0' && !is_space(fp->params[i]) &&
               n + 1U < sizeof(arg2))
            arg2[n++] = fp->params[i++];
        arg2[n] = '\0';
    }

    if (q9_strieq(arg1, "-m")) {
        mem_mode = 1;
        target = arg2;
    } else {
        target = arg1;
    }

    if (target[0] == '\0') {
        q9_putln(Q9_PATH_STDERR, "usage: ident [-m] NAME_OR_PATH");
        return 1;
    }

    if (mem_mode) {
        const void *head = 0;
        int32_t rc = q9_link(target, 0U, &head);
        int res;
        if (rc < 0 || head == 0) {
            q9_puts(Q9_PATH_STDERR, "ident: module not found: ");
            q9_putln(Q9_PATH_STDERR, target);
            return 1;
        }
        res = inspect_module((const uint8_t *)head, le32((const uint8_t *)head, 0x04U));
        (void)q9_unlink(head);
        return res;
    }

    {
        int32_t p = q9_open(target, Q9_READ);
        uint32_t total = 0U;
        int32_t n;
        if (p < 0) {
            q9_puts(Q9_PATH_STDERR, "ident: cannot open ");
            q9_puts(Q9_PATH_STDERR, target);
            q9_puts(Q9_PATH_STDERR, " (error ");
            q9_putu32(Q9_PATH_STDERR, (uint32_t)(-p));
            q9_putln(Q9_PATH_STDERR, ")");
            return 1;
        }
        while (total < IDENT_BUF_SIZE) {
            n = q9_read((uint32_t)p, buf + total, IDENT_BUF_SIZE - total);
            if (n <= 0)
                break;
            total += (uint32_t)n;
        }
        (void)q9_close((uint32_t)p);
        return inspect_module(buf, total);
    }
}

#pragma GCC visibility pop
