#pragma once
#include <stdint.h>

/* Bounded HTTP/1.x response reader. No heap allocation or body buffering
 * beyond one receive block. Return zero only for a complete 200 response. */
struct http_reader {
    int (*read)(void *,uint8_t *,unsigned);
    int (*write)(void *,const uint8_t *,unsigned);
    void *context;
    unsigned pos,end,total;
    uint8_t data[1024];
};
static int http_fill(struct http_reader *s)
{
    if(s->pos<s->end) return 1;
    int n=s->read(s->context,s->data,sizeof s->data);
    if(n<=0) return n;
    if((unsigned)n>sizeof s->data) return -1;
    s->pos=0;s->end=n;
    return 1;
}
/* Count the entire wire line. Keep only a bounded prefix for fields
 * whose values can be ignored. Never interpret truncated framing. */
static int http_line(struct http_reader *s,char *line,unsigned cap,unsigned limit)
{
    unsigned n=0;
    for(;;) {
        if(http_fill(s)!=1) return -1;
        unsigned c=s->data[s->pos++];
        if(c=='\r') {
            if(http_fill(s)!=1 || s->data[s->pos++]!='\n') return -1;
            line[n<cap?n:cap-1]=0;
            return (int)n;
        }
        if((c<32 && c!='\t') || c==127 || n>=limit) return -1;
        if(n+1<cap) line[n]=(char)c;
        n++;
    }
}
static int http_equal(const char *a,const char *b)
{
    while(*a) {
        unsigned c=(uint8_t)*a++;
        if(c>='A' && c<='Z') c+=32;
        if(c!=(unsigned)*b++) return 0;
    }
    return !*b;
}
static int http_number(const char *p,unsigned base,unsigned *out)
{
    unsigned n=0;
    if(!*p) return -1;
    while(*p) {
        unsigned c=(uint8_t)*p++;
        if(c>='0' && c<='9') c-='0';
        else if(c>='a' && c<='f') c=c-'a'+10;
        else if(c>='A' && c<='F') c=c-'A'+10;
        else return -1;
        if(c>=base || n>(UINT32_MAX-c)/base) return -1;
        n=n*base+c;
    }
    *out=n;
    return 0;
}
static int http_body(struct http_reader *s,unsigned left,int until_eof)
{
    while(left || until_eof) {
        int rc=http_fill(s);
        if(rc<=0) return until_eof && !rc?0:-1;
        unsigned n=s->end-s->pos;
        if(!until_eof && n>left) n=left;
        if(n>UINT32_MAX-s->total || s->write(s->context,s->data+s->pos,n)) return -1;
        s->pos+=n;s->total+=n;
        if(!until_eof) left-=n;
    }
    return 0;
}
static int http_response(struct http_reader *s)
{
    char line[1024];
    int n=http_line(s,line,sizeof line,sizeof line-1);
    if(n<12 || (n>12 && line[12]!=' ')) return -1;
    line[12]=0;
    if(!http_equal(line,"http/1.0 200") && !http_equal(line,"http/1.1 200")) return -1;
    unsigned length=0,known=0,chunked=0,bytes=0;
    while((n=http_line(s,line,sizeof line,16384-bytes))>0) {
        bytes+=n+2;
        if(bytes>16384) return -1;
        char *value=line;
        while(*value && *value!=':') {
            if(*value<=' ') return -1;
            value++;
        }
        if(!*value || value==line) return -1;
        *value++=0;
        if((unsigned)n>=sizeof line) {
            if(http_equal(line,"content-length") || http_equal(line,"transfer-encoding") ||
               http_equal(line,"content-encoding")) return -1;
            continue;
        }
        while(*value==' ' || *value=='\t') value++;
        while(n && (line[n-1]==' ' || line[n-1]=='\t')) line[--n]=0;
        if(http_equal(line,"content-length")) {
            if(known || chunked || http_number(value,10,&length)) return -1;
            known=1;
        } else if(http_equal(line,"transfer-encoding")) {
            if(known || chunked || !http_equal(value,"chunked")) return -1;
            chunked=1;
        } else if(http_equal(line,"content-encoding") && !http_equal(value,"identity")) return -1;
    }
    if(n<0) return -1;
    if(!chunked) return http_body(s,length,!known);
    for(;;) {
        if(http_line(s,line,sizeof line,sizeof line-1)<=0 || http_number(line,16,&length)) return -1;
        if(!length) {
            while((n=http_line(s,line,sizeof line,16384-bytes))>0) {
                bytes+=n+2;
                if(bytes>16384) return -1;
            }
            return n;
        }
        if(http_body(s,length,0) || http_line(s,line,sizeof line,sizeof line-1)!=0) return -1;
    }
}
