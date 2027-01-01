/* Host test of the account file and the password hash. Prints one field for the comparison with
 * an independent PBKDF2 implementation in account_test.py. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../account.h"

int main(void)
{
    static const uint8_t salt[ACCOUNT_SALT] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 255};
    char field[ACCOUNT_FIELD_MAX], text[ACCOUNT_FILE_MAX];
    struct account a;
    const char *line;
    uint32_t owner;

    account_make("Grüße 2027", salt, field);
    assert(strlen(field) < sizeof field);
    assert(account_check(field, "Grüße 2027"));
    assert(!account_check(field, "Grüße 2028") && !account_check(field, ""));
    assert(account_check("", "anything"));                    /* no password set */
    assert(!account_check("secret", "secret"));                /* clear text never matches */
    assert(!account_check("*", "*") && !account_check("$q9p$0$", "") && !account_check("$q9p$1$00", ""));
    assert(!account_check("$q9p$99999999999$", "x"));
    field[strlen(field)-1] ^= 1;
    assert(!account_check(field, "Grüße 2027"));
    field[strlen(field)-1] ^= 1;

    assert(account_owner("0.0", &owner) && !owner);
    assert(account_owner("12.345", &owner) && owner == (12U << 16 | 345U));
    assert(!account_owner("1", &owner) && !account_owner("1.", &owner) && !account_owner(".1", &owner));
    assert(!account_owner("65536.0", &owner) && !account_owner("1.2x", &owner) && !account_owner("-1.0", &owner));

    snprintf(text, sizeof text, "# comment\r*,x,0.0\rsuper,%s,0.0,128,.,/dd,q9sh\n"
             "broken,,x,128\rada,,1.1,128,.,/r0/HOME/ada,", field);
    assert(account_find(text, "super", &a, &line) && !a.owner && !strcmp(a.pass, field) &&
           !strncmp(line, "super,", 6) && !strcmp(a.exec, ".") && !strcmp(a.program, "q9sh"));
    assert(account_find(text, "ada", &a, 0) && a.owner == (1U << 16 | 1U) &&
           !strcmp(a.data, "/r0/HOME/ada") && !a.program[0]);
    assert(!account_find(text, "broken", &a, 0) && !account_find(text, "*", &a, 0) &&
           !account_find(text, "", &a, 0) && !account_find(text, "sup", &a, 0));
    memset(text, 'x', 200); strcpy(text+200, ",,0.0\r");           /* too long a name is not cut */
    assert(!account_find(text, "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx", &a, 0));
    puts(field);
    return 0;
}
