#include "../scf_common/stream.h"
#include <assert.h>
#include <string.h>
struct sink { unsigned count; uint8_t bytes[32]; };
static unsigned emit(void *ctx, uint8_t byte)
{
    struct sink *out=ctx;
    if (out->count==sizeof(out->bytes)) return 246;
    out->bytes[out->count++]=byte;
    return 0;
}
static int next(void *ctx, enum scf_action *action)
{
    const int **cursor = ctx;
    int c = *(*cursor)++;
    if (action && (c == 13 || c == 10)) *action = SCF_END;
    return c;
}

int main(void)
{
    struct sink out={0};
    uint32_t column=0;
    struct scf_stream s={.eor=13,.upper=1,.auto_lf=1,.nulls=1,.column=&column,
                         .context=&out,.emit=emit};
    unsigned count;
    const uint8_t input[]="abc\rdef";
    assert(!scf_output(&s,input,7,1,&count));
    assert(count==4 && !column && out.count==6 && !memcmp(out.bytes,"ABC\r\n",6));
    out.count=0;
    assert(!scf_output(&s,input,7,0,&count));
    assert(count==7 && !memcmp(out.bytes,input,7));
    out.count=31;
    assert(scf_output(&s,input,7,0,&count)==246 && count==1);

    /* Tab stops count characters, also after UTF-8. Raw output keeps the tab. */
    static const struct { const char *text, *shown; } tabs[] = {
        {"1\t/dd\r", "1       /dd\r\n"}, {"1234567\tx\r", "1234567 x\r\n"},
        {"\tx\r", "        x\r\n"}, {"12345678\tx\r", "12345678        x\r\n"},
        {"\xc3\xa4\xe2\x82\xac\tx\r", "\xc3\xa4\xe2\x82\xac      x\r\n"}};
    struct scf_stream t={.eor=13,.auto_lf=1,.tab=9,.tab_size=8,.column=&column,.context=&out,.emit=emit};
    for (unsigned i=0; i<sizeof tabs/sizeof tabs[0]; ++i) {
        unsigned n=strlen(tabs[i].text);
        out.count=0;
        assert(!scf_output(&t,(const uint8_t *)tabs[i].text,n,1,&count));
        assert(count==n && !column && out.count==strlen(tabs[i].shown) &&
               !memcmp(out.bytes,tabs[i].shown,out.count));
        out.count=0;
        assert(!scf_output(&t,(const uint8_t *)tabs[i].text,n,0,&count));
        assert(count==n && out.count==n && !memcmp(out.bytes,tabs[i].text,n));
    }
    /* The column survives from one call to the next. */
    out.count=0;
    assert(!scf_output(&t,(const uint8_t *)"abc",3,1,&count) && column==3);
    assert(!scf_output(&t,(const uint8_t *)"\t",1,1,&count) && column==8 && out.count==8);
    t.tab_size=0; out.count=0;
    assert(!scf_output(&t,(const uint8_t *)"\t",1,1,&count) && out.count==1 && out.bytes[0]==' ');
    t.tab=0; out.count=0;
    assert(!scf_output(&t,(const uint8_t *)"\t",1,1,&count) && out.count==1 && out.bytes[0]==9);

    uint8_t line[3], skip=0;
    unsigned len=0;
#define edit(ch,action) scf_edit(&s,ch,action,&skip,line,&len,sizeof(line),10,1)
    assert(edit(4,SCF_EOF)==SCF_EMPTY_EOF);
    assert(edit('a',SCF_DATA)==SCF_MORE && line[0]=='A');
    assert(edit(4,SCF_EOF)==SCF_MORE);
    assert(edit(8,SCF_BACK)==SCF_MORE && len==0);
    assert(edit('b',SCF_DATA)==SCF_MORE);
    assert(edit('c',SCF_DATA)==SCF_MORE);
    assert(edit('d',SCF_DATA)==SCF_MORE && len==2);
    assert(edit(13,SCF_END)==SCF_RECORD && !memcmp(line,"BC\r",3));
    len=0;
    assert(edit(10,SCF_END)==SCF_MORE && len==0);
    assert(edit('e',SCF_DATA)==SCF_MORE);
    assert(edit(21,SCF_DELETE)==SCF_MORE && len==0);
    const int events[] = {'a',-256,13,10,'b',13,0,255,-1,-257};
    const int *cursor = events;
    assert(scf_input(&cursor,next,&s,&skip,line,&len,3,3,1)==-256);
    assert(len==1 && line[0]=='A');
    assert(!scf_input(&cursor,next,&s,&skip,line,&len,3,3,1));
    assert(len==2 && line[1]==13);
    len=0;
    assert(!scf_input(&cursor,next,&s,&skip,line,&len,3,3,1));
    assert(len==2 && !memcmp(line,"B\r",2));
    len=0;
    assert(scf_input(&cursor,next,0,0,line,&len,3,3,0)==-1);
    assert(len==2 && line[0]==0 && line[1]==255);
    assert(scf_input(&cursor,next,0,0,line,&len,3,3,0)==-257);
    return 0;
}
