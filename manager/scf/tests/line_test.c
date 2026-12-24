#include <assert.h>
#include <string.h>
#include "q9errno.h"
#include "../scf_common/terminal.h"
#include "../scf_common/line.h"

static int next(void *ctx, enum scf_action *action)
{
    const int **input = ctx;
    int c = *(*input)++;
    if (c == 13 || c == 10) *action = SCF_END;
    if (c == 1) *action = SCF_HOME;
    if (c == 5) *action = SCF_LAST;
    if (c == 4) *action = SCF_EOF;
    return c;
}

int main(void)
{
    struct q9a_scf_path_options options = {.pd_eorch=13,.pd_insm=255};
    struct scf_stream stream = scf_stream_for(&options,0,0);
    struct q9_scf_preset r = {.breaks=(1U<<9)|(1U<<14)|(1U<<16)};
    uint8_t escape = 0;
    int more;
    uint8_t skip = 0;
    const int keys[] = {'a','c',27,-256,'[',-256,'D','b',9,16,14,13,
                        10,4,16,1,27,'[','3','~',5,'!',13};
    const int *p = keys;
#define run() line_input(&p,next,&stream,&skip,&r,&escape,&more)
    assert(run()==-256 && escape==27);
    assert(run()==-256 && escape=='[');
    assert(run()==4 && more && r.cursor==2 && !memcmp(r.text,"ab\tc",4));
    memcpy(r.text,"abc",3);
    assert(run()==4 && more && r.text[2]==16);
    memcpy(r.text,"abc",3);
    assert(run()==4 && more && r.text[2]==14);
    memcpy(r.text,"abc",3);
    assert(run()==4 && !more && !strcmp(r.text,"abc\r"));
    r.length = r.cursor = 0;
    assert(run()==-Q9_ERR_EOF);
    assert(run()==1 && more && r.text[0]==16);
    memcpy(r.text,"old",3);
    r.length=r.cursor=3;
    assert(run()==4 && !strcmp(r.text,"ld!\r"));
    r.length = 255;
    assert(!valid_preset(&r));
    r.length = 0;
    assert(!valid_preset(&r));
    memset(r.text,'a',254);
    r.length = r.cursor = 254;
    assert(valid_preset(&r));
    const int end[] = {'x',13};
    p = end;
    assert(run()==255 && r.text[254]==13 && !r.text[255]);
    return 0;
}
