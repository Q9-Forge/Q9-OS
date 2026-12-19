#include "q9private_line.h"
#include <assert.h>
#include <string.h>

static const char *input;
static unsigned notices;
static int key(void)
{
    assert(*input);
    return *input++;
}
static void notice(const char *s)
{
    assert(strstr(s,"hidden") || strstr(s,"Too long"));
    notices++;
}
int main(void)
{
    uint8_t field[8]={0};
    input="\rabc\r1234567x\b8\r";
    assert(q9_private_line(field,8,8,key,notice)==8);
    assert(!memcmp(field,"12345678",8) && notices==1);
    input="overflow!ignored\rabc\r";
    assert(q9_private_line(field,1,8,key,notice)==3);
    assert(!memcmp(field,"abc\0\0\0\0\0",8) && notices==3);
    input="ab\033";
    assert(q9_private_line(field,1,8,key,notice)<0);
    q9_clear_private(field,sizeof field);
    assert(!memcmp(field,(uint8_t[8]){0},8));
}
