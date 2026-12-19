#include <assert.h>
#include <string.h>
#include <stdio.h>
#include "../common/http.h"

struct fixture { const char *input;unsigned block;char output[128];unsigned used; };
static int read_part(void *ctx,uint8_t *dst,unsigned size)
{
    struct fixture *f=ctx;
    unsigned n=strlen(f->input);
    if(n>f->block) n=f->block;
    if(n>size) n=size;
    memcpy(dst,f->input,n);f->input+=n;
    return (int)n;
}
static int write_part(void *ctx,const uint8_t *data,unsigned n)
{
    struct fixture *f=ctx;
    if(n>sizeof f->output-f->used) return -1;
    memcpy(f->output+f->used,data,n);
    f->used+=n;
    return 0;
}
static void check(const char *response,const char *expected)
{
    for(unsigned i=1;i<=128;i++) {
        struct fixture f={.input=response,.block=i};
        struct http_reader reader={.read=read_part,.write=write_part,.context=&f};
        int rc=http_response(&reader);
        if(expected) assert(!rc && reader.total==strlen(expected) &&
                            f.used==reader.total && !memcmp(f.output,expected,f.used));
        else assert(rc<0);
    }
}
#define OK "HTTP/1.1 200 OK\r\n"
#define CHUNK "Transfer-Encoding: chunked\r\n"
int main(void)
{
    check(OK "content-Length: 4\r\n\r\n1234","1234");
    check(OK "Content-Length: 0\r\n\r\n","");
    check("HTTP/1.0 200 OK\r\n\r\nhello","hello");
    check(OK CHUNK "\r\n1\r\nA\r\n3\r\nBCD\r\n0\r\nTrailer: test\r\n\r\n","ABCD");
    check(OK CHUNK "\r\n0\r\n",NULL);
    check(OK CHUNK "\r\n12\r\nA",NULL);
    check(OK "Content-Length: 5\r\n\r\n1234",NULL);
    check(OK "Content-Length: 4294967296\r\n\r\n",NULL);
    check(OK "Content-Length: 0\r\n" CHUNK "\r\n",NULL);
    check(OK "Content-Length: 0\r\nContent-Length: 0\r\n\r\n",NULL);
    check(OK "Content-Encoding: gzip\r\n\r\n",NULL);
    check("HTTP/1.0 302 Found\r\n\r\n",NULL);
    check("HTTP/1.1 404 Not Found\r\n\r\n",NULL);
    static char long_header[17000];
    snprintf(long_header,sizeof long_header,OK "X-Long: %01984d\r\nContent-Length: 2\r\n\r\nok",0);
    check(long_header,"ok");
    snprintf(long_header,sizeof long_header,OK "Content-Length: 2%1100s3\r\n\r\nok", "");
    check(long_header,NULL);
    snprintf(long_header,sizeof long_header,OK "X-Long: %016380d\r\n\r\n",0);
    check(long_header,NULL);
    snprintf(long_header,sizeof long_header,OK "X-Long: %02000d\nBad\r\n\r\n",0);
    check(long_header,NULL);
    puts("PASS fragmented HTTP, lengths, chunks, EOF, truncation and invalid framing");
}
