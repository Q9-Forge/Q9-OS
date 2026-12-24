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
    struct q9_line r = {.history={3,'o','l','d',0}};
    uint8_t skip = 0;
    const int keys[] = {'a','c',27,-256,'[',-256,'D','b',9,16,14,13,
                        10,4,16,1,27,'[','3','~',5,'!',13};
    const int *p = keys;
#define run() line_input(&p,next,&stream,&skip,&r)
    assert(run()==-256 && r.escape==27);
    assert(run()==-256 && r.escape=='[');
    assert(run()==4 && r.complete && r.cursor==2 && !strcmp(r.text,"abc"));
    assert(run()==4 && !r.complete && !strcmp(r.text,"abc\r"));
    r.length = r.cursor = 0;
    assert(run()==-Q9_ERR_EOF);
    assert(run()==4 && !strcmp(r.text,"ld!\r"));
    r.length = 255;
    assert(run()==-Q9_ERR_PARAM);
    r.length = 0;
    assert(run()==-Q9_ERR_PARAM);
    const int end[] = {16,'x',13};
    memset(r.history,255,sizeof r.history);
    r.cursor = r.recall = 0;
    p = end;
    assert(run()==2 && !strcmp(r.text,"x\r"));
    r.length = r.cursor = 254;
    p = end+1;
    assert(run()==255 && r.text[254]==13 && !r.text[255]);
    return 0;
}
