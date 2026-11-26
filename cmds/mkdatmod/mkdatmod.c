//-------------------------------------------------------------------------------------------------
// File:         mkdatmod.c
//
// Description:  mkdatmod packs a file into a data module of the Q9-System, or takes the module
//               header and footer off again (-r). Header parity and CRC are computed here.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-26| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-26| 0.11| Own wording of the help lines -n and -r                                  | cla
//---------+-----+--------------------------------------------------------------------------+------
//
// Usage:   mkdatmod [-tp=68k] [-to=osk] [-n=<name>] [-b=<k>] [-r] <in> <out>
// Layout: module header $00-$2F (sync, revision, size, owner 0, name offset, access, type and
// language "data", attributes, edition 1, header parity at $2E), data offset at $30; the name
// with its NUL, padded to 16 bytes, at $40; then the data size (long), the data signature
// (long) and the data; zero fill so that data and the 3-byte CRC end on a 16-byte boundary.
// Only 68k targets are supported. The option values and texts stay as the tool chains expect.

#include <stdio.h>
#include <string.h>

#define BUF             4096        // copy buffer
#define HDR_MAX         512         // header buffer, also the largest data offset
#define DATA_SIG        0x4D6BD861L // signature in front of the data

// Module header
#define MH_SYNC         0x00        // sync word
#define MH_SYSREV       0x02        // header revision
#define MH_SIZE         0x04        // module size
#define MH_NAME         0x0C        // offset of the name
#define MH_ACCESS       0x10        // access permissions
#define MH_TYPELANG     0x12        // type and language
#define MH_ATTREV       0x14        // attributes and revision
#define MH_EDITION      0x16        // edition
#define MH_PARITY       0x2E        // header parity
#define MH_DATA         0x30        // offset of the data (data modules)
#define MH_READ_LEN     0x34        // header bytes read first by -r
#define MH_NAME_AREA    0x40        // where the name starts
#define NAME_OFS        0x40L       // value of MH_NAME: offset of the name area

#define SYNC_WORD       0x4AFCL     // sync word
#define SYNC_HI         0x4A        // its first byte
#define SYNC_LO         0xFC        // its second byte
#define SYSREV_1        1L          // header revision
#define ACCESS_DATA     0x0111L     // access permissions of a data module
#define TYPELANG_DATA   0x0400L     // type data, language none
#define TYPE_MASK       0x0F        // type byte: type field
#define TYPE_DATA       4           // module type: data
#define ATTREV_DATA     0x8000L     // attributes: re-entrant
#define EDITION_1       1L          // edition
#define PARITY_ALL      0xFFFFL     // parity complement
#define PREFIX_LEN      8           // data size and data signature in front of the data
#define SIZE_BACK       8           // data size, counted back from the data offset
#define SIG_OFS         4           // data signature after the data size
#define CRC_LEN         3           // CRC at the end of the module
#define ALIGN           16          // name area and module size granularity
#define ALIGN_UP        15          // ALIGN - 1, to round up
#define NAME_NUL        1           // terminating zero of the name

// Module CRC (polynomial $800063)
#define CRC_INIT        0xFFFFFFL   // start value and final complement
#define CRC_CARRY       0x1000000L  // bit shifted out of the 24-bit CRC
#define CRC_POLY        0x1800063L  // polynomial with that bit
#define CRC_MASK        0xFFFFFFL   // 24-bit CRC

static unsigned char g_buf[BUF];
static unsigned char g_hdr[HDR_MAX];
static long g_crc;

//-------------------------------------------------------------------------------------------------
// Function:     crc_add
// Description:  Feeds bytes into the module CRC.
// Parameter:    unsigned char *p                 bytes
//               long n                           number of bytes
// Return:       -
//-------------------------------------------------------------------------------------------------
static void crc_add(unsigned char *p, long n)
{
    long i;
    int b;

    for (i = 0; i < n; i = i + 1) {
        g_crc = g_crc ^ ((long)p[i] << 16);
        for (b = 0; b < 8; b = b + 1) {
            g_crc = g_crc << 1;
            if ((g_crc & CRC_CARRY) != 0) {
                g_crc = g_crc ^ CRC_POLY;
            }
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     put_l
// Description:  Stores a big-endian long.
// Parameter:    unsigned char *p                 target
//               long v                           value
// Return:       -
//-------------------------------------------------------------------------------------------------
static void put_l(unsigned char *p, long v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

//-------------------------------------------------------------------------------------------------
// Function:     put_w
// Description:  Stores a big-endian word.
// Parameter:    unsigned char *p                 target
//               long v                           value
// Return:       -
//-------------------------------------------------------------------------------------------------
static void put_w(unsigned char *p, long v)
{
    p[0] = (unsigned char)(v >> 8);
    p[1] = (unsigned char)v;
}

//-------------------------------------------------------------------------------------------------
// Function:     get_l
// Description:  Reads a big-endian long.
// Parameter:    unsigned char *p                 source
// Return:       long                             value
//-------------------------------------------------------------------------------------------------
static long get_l(unsigned char *p)
{
    return ((long)p[0] << 24) | ((long)p[1] << 16) | ((long)p[2] << 8) |
           (long)p[3];
}

//-------------------------------------------------------------------------------------------------
// Function:     usage
// Description:  Prints the help text.
// Parameter:    -
// Return:       -
//-------------------------------------------------------------------------------------------------
static void usage(void)
{
    printf("Syntax: mkdatmod [<opts>] <in-file name> <out-file name>\n");
    printf("Function: Packages up a file into a Q9 data module\n");
    printf("Options:\n");
    printf("   -b[=]<size>[k|K] Size of the copy buffer (accepted, ignored)\n");
    printf("   -n[=]<name>      module name (default: name of the input file)\n");
    printf("   -r               unpack: strip module header and CRC again\n");
    printf("   -to[=]<name>     Target operating system: osk or os9 (Q9-System 68k)\n");
    printf("   -tp[=]<name>     Target processor: 68k family only\n");
}

//-------------------------------------------------------------------------------------------------
// Function:     optval
// Description:  Value of an option "-x=val" or "-xval".
// Parameter:    char *a                          option
//               int skip                         length of the option name with its dash
// Return:       char *                           value
//-------------------------------------------------------------------------------------------------
static char *optval(char *a, int skip)
{
    a = a + skip;
    if (*a == '=') {
        a = a + 1;
    }
    return a;
}

//-------------------------------------------------------------------------------------------------
// Function:     base_name
// Description:  Last component of a path.
// Parameter:    char *s                          path
// Return:       char *                           last component
//-------------------------------------------------------------------------------------------------
static char *base_name(char *s)
{
    char *b;

    b = s;
    while (*s != 0) {
        if (*s == '/') {
            b = s + 1;
        }
        s = s + 1;
    }
    return b;
}

//-------------------------------------------------------------------------------------------------
// Function:     size_of
// Description:  Length of a file, found by reading through it; the file is opened again
//               afterwards, which also works with a C library whose rewind does nothing.
// Parameter:    char *name                       file name
// Return:       long                             length, or -1 if it cannot be opened
//-------------------------------------------------------------------------------------------------
static long size_of(char *name)
{
    FILE *f;
    long n;
    long k;

    f = fopen(name, "r");
    if (f == 0) {
        return -1;
    }
    n = 0;
    for (;;) {
        k = (long)fread(g_buf, 1, BUF, f);
        if (k <= 0) {
            break;
        }
        n = n + k;
    }
    fclose(f);
    return n;
}

//-------------------------------------------------------------------------------------------------
// Function:     pack
// Description:  Builds the data module.
// Parameter:    char *in                         input file
//               char *out                        output file
//               char *name                       module name
// Return:       int                              0, or 1 on an error
//-------------------------------------------------------------------------------------------------
static int pack(char *in, char *out, char *name)
{
    FILE *fi;
    FILE *fo;
    long dsize;
    long nlen;
    long narea;
    long doff;
    long msize;
    long fill;
    long k;
    long i;
    long par;
    unsigned char crc[CRC_LEN];

    dsize = size_of(in);
    fi = (dsize < 0) ? 0 : fopen(in, "r");
    if (fi == 0) {
        fprintf(stderr, "mkdatmod: can't open \"%s\"\n", in);
        return 1;
    }
    nlen = (long)strlen(name);
    narea = ((nlen + NAME_NUL + ALIGN_UP) / ALIGN) * ALIGN;
    if (MH_NAME_AREA + narea + PREFIX_LEN > HDR_MAX) {
        fprintf(stderr, "mkdatmod: module name too long\n");
        fclose(fi);
        return 1;
    }
    doff = MH_NAME_AREA + narea + PREFIX_LEN;
    msize = ((doff + dsize + CRC_LEN + ALIGN_UP) / ALIGN) * ALIGN;
    for (i = 0; i < doff; i = i + 1) {
        g_hdr[i] = 0;
    }
    put_w(g_hdr, SYNC_WORD);
    put_w(g_hdr + MH_SYSREV, SYSREV_1);
    put_l(g_hdr + MH_SIZE, msize);
    put_l(g_hdr + MH_NAME, NAME_OFS);
    put_w(g_hdr + MH_ACCESS, ACCESS_DATA);
    put_w(g_hdr + MH_TYPELANG, TYPELANG_DATA);
    put_w(g_hdr + MH_ATTREV, ATTREV_DATA);
    put_w(g_hdr + MH_EDITION, EDITION_1);
    put_l(g_hdr + MH_DATA, doff);
    for (i = 0; i < nlen; i = i + 1) {
        g_hdr[MH_NAME_AREA + i] = (unsigned char)name[i];
    }
    put_l(g_hdr + MH_NAME_AREA + narea, dsize);
    put_l(g_hdr + MH_NAME_AREA + narea + SIG_OFS, DATA_SIG);
    par = 0;
    for (i = 0; i < MH_PARITY; i = i + 2) {
        par = par ^ (((long)g_hdr[i] << 8) | (long)g_hdr[i + 1]);
    }
    put_w(g_hdr + MH_PARITY, par ^ PARITY_ALL);

    fo = fopen(out, "w");
    if (fo == 0) {
        fprintf(stderr, "mkdatmod: can't create \"%s\"\n", out);
        fclose(fi);
        return 1;
    }
    g_crc = CRC_INIT;
    crc_add(g_hdr, doff);
    fwrite(g_hdr, 1, (int)doff, fo);
    for (;;) {
        k = (long)fread(g_buf, 1, BUF, fi);
        if (k <= 0) {
            break;
        }
        crc_add(g_buf, k);
        fwrite(g_buf, 1, (int)k, fo);
    }
    fclose(fi);
    fill = msize - CRC_LEN - doff - dsize;
    for (i = 0; i < fill; i = i + 1) {
        g_buf[i] = 0;
    }
    crc_add(g_buf, fill);
    fwrite(g_buf, 1, (int)fill, fo);
    g_crc = (g_crc & CRC_MASK) ^ CRC_INIT;
    crc[0] = (unsigned char)(g_crc >> 16);
    crc[1] = (unsigned char)(g_crc >> 8);
    crc[2] = (unsigned char)g_crc;
    fwrite(crc, 1, CRC_LEN, fo);
    if (ferror(fo) != 0) {
        fprintf(stderr, "mkdatmod: error writing \"%s\"\n", out);
        fclose(fo);
        return 1;
    }
    fclose(fo);
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     unpack
// Description:  Takes the header and footer off a data module (-r).
// Parameter:    char *in                         data module
//               char *out                        output file
// Return:       int                              0, or 1 on an error
//-------------------------------------------------------------------------------------------------
static int unpack(char *in, char *out)
{
    FILE *fi;
    FILE *fo;
    long doff;
    long dsize;
    long k;
    long want;

    fi = fopen(in, "r");
    if (fi == 0) {
        fprintf(stderr, "mkdatmod: can't open \"%s\"\n", in);
        return 1;
    }
    if (fread(g_hdr, 1, MH_READ_LEN, fi) != MH_READ_LEN || g_hdr[MH_SYNC] != SYNC_HI ||
        g_hdr[1] != SYNC_LO || (g_hdr[MH_TYPELANG] & TYPE_MASK) != TYPE_DATA) {
        fprintf(stderr, "mkdatmod: \"%s\" is not a data module\n", in);
        fclose(fi);
        return 1;
    }
    doff = get_l(g_hdr + MH_DATA);
    if (doff < MH_NAME_AREA || doff > HDR_MAX) {
        fprintf(stderr, "mkdatmod: bad data offset in \"%s\"\n", in);
        fclose(fi);
        return 1;
    }
    if (fread(g_hdr + MH_READ_LEN, 1, (int)(doff - MH_READ_LEN), fi) != (doff - MH_READ_LEN)) {
        fprintf(stderr, "mkdatmod: \"%s\" too short\n", in);
        fclose(fi);
        return 1;
    }
    dsize = get_l(g_hdr + doff - SIZE_BACK);
    fo = fopen(out, "w");
    if (fo == 0) {
        fprintf(stderr, "mkdatmod: can't create \"%s\"\n", out);
        fclose(fi);
        return 1;
    }
    while (dsize > 0) {
        want = (dsize > BUF) ? BUF : dsize;
        k = (long)fread(g_buf, 1, (int)want, fi);
        if (k <= 0) {
            break;
        }
        fwrite(g_buf, 1, (int)k, fo);
        dsize = dsize - k;
    }
    fclose(fi);
    fclose(fo);
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Reads the options, then packs or unpacks.
// Parameter:    int argc                         number of arguments
//               char **argv                      options, input and output file
// Return:       int                              0, or 1 on an error
//-------------------------------------------------------------------------------------------------
int main(int argc, char **argv)
{
    char *in;
    char *out;
    char *name;
    char *v;
    int rev;
    int i;

    in = 0;
    out = 0;
    name = 0;
    rev = 0;
    for (i = 1; i < argc; i = i + 1) {
        if (argv[i][0] != '-') {
            if (in == 0) {
                in = argv[i];
            } else if (out == 0) {
                out = argv[i];
            } else {
                fprintf(stderr, "mkdatmod: too many file names\n");
                return 1;
            }
        } else if (strcmp(argv[i], "-?") == 0) {
            usage();
            return 0;
        } else if (strncmp(argv[i], "-tp", 3) == 0) {
            v = optval(argv[i], 3);
            if (strstr(v, "68") == 0 && strcmp(v, "010") != 0 &&
                strcmp(v, "020") != 0 && strcmp(v, "030") != 0 &&
                strcmp(v, "040") != 0 && strcmp(v, "060") != 0 &&
                strcmp(v, "070") != 0 && strcmp(v, "cpu32") != 0) {
                fprintf(stderr,
                        "mkdatmod: target processor \"%s\" not supported (68k only)\n", v);
                return 1;
            }
        } else if (strncmp(argv[i], "-to", 3) == 0) {
            v = optval(argv[i], 3);
            if (strcmp(v, "osk") != 0 && strcmp(v, "OSK") != 0 &&
                strcmp(v, "os9") != 0) {
                fprintf(stderr,
                        "mkdatmod: target system \"%s\" not supported (68k only)\n", v);
                return 1;
            }
        } else if (argv[i][1] == 'n') {
            name = optval(argv[i], 2);
        } else if (argv[i][1] == 'b') {
            // copy buffer size: accepted, a fixed buffer is used
        } else if (argv[i][1] == 'r') {
            rev = 1;
        } else {
            fprintf(stderr, "mkdatmod: unknown option \"%s\"\n", argv[i]);
            return 1;
        }
    }
    if (in == 0 || out == 0) {
        usage();
        return 1;
    }
    if (rev != 0) {
        return unpack(in, out);
    }
    if (name == 0) {
        name = base_name(in);
    }
    return pack(in, out, name);
}
