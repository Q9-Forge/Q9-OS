//-------------------------------------------------------------------------------------------------
// File:         directory_test.c
//
// Description:  Host test of the q9sh wildcards and Tab completion with OS-9 and OS-9000
//               directory records. directory_test.py builds and runs it.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 27-01-02| 0.10| Initial version                                                          | cla
//---------+-----+--------------------------------------------------------------------------+------
#include "../q9sh.c"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RECORDS 160
static unsigned char image[RECORDS * DIR_RECORD_OS9K];
static long image_size, image_at;

int32_t test_open(const char *name, uint16_t mode) { (void)name; (void)mode; image_at = 0; return 3; }
int32_t test_close(uint32_t path) { (void)path; return 0; }
int32_t test_read(uint32_t path, void *buffer, uint32_t size)
{
    (void)path;
    if ((long)size > image_size - image_at) size = (uint32_t)(image_size - image_at);
    memcpy(buffer, image + image_at, (size_t)size);
    image_at += size;
    return (int32_t)size;
}

static void add(int os9k, const char *name)
{
    unsigned char *p = image + image_size;
    size_t n = strlen(name);
    memset(p, 0, DIR_RECORD_OS9K);
    memcpy(p, name, n);
    if (os9k) memcpy(p + 60, "\x79\x31\x69\x78", 4);
    else if (n) { p[n - 1] |= 0x80; memcpy(p + 29, "\x79\x31\x69", 3); }
    image_size += os9k ? DIR_RECORD_OS9K : DIR_RECORD_CLASSIC;
}

static void expand(const char *word_in, const char *expected)
{
    static Q9SH_State st;
    char in[LINE_MAX], out[1024] = "";
    long pos = 0;
    strcpy(in, word_in);
    expand_glob_word(&st, in, out, &pos, sizeof(out));
    if (strcmp(out, expected)) { printf("FAIL %s: [%s], expected [%s]\n", word_in, out, expected); exit(1); }
}

int main(void)
{
    static const char long_name[] = "a-name-with-exactly-43-characters-in-it.abc";
    char matches[TAB_MAX_MATCHES][TAB_NAME_MAX];
    for (int os9k = 0; os9k < 2; ++os9k) {
        image_size = 0;
        add(os9k, ".."); add(os9k, "."); add(os9k, "wallpaper"); add(os9k, "");
        add(os9k, "w4"); add(os9k, "w2"); add(os9k, "w3"); add(os9k, ".hidden"); add(os9k, "x");
        if (os9k) { add(1, long_name); add(1, "\xc3\xa4pfel"); }
        expand("w?", "w2 w3 w4");
        expand("/dd/w*", "/dd/w2 /dd/w3 /dd/w4 /dd/wallpaper");
        expand("x*", "x");
        expand(".h*", ".hidden");
        expand("none*", "");
        if (os9k) expand("a-*", long_name);
        if (os9k) expand("\xc3\xa4*", "\xc3\xa4pfel");
        long count = 0;
        tab_scan_dir("/dd", "wall", 4, matches, &count);
        assert(count == 1 && !strcmp(matches[0], "wallpaper"));
        printf("PASS q9sh wildcards and Tab completion: %s directory\n", os9k ? "OS-9000" : "OS-9");
    }
    return 0;
}
