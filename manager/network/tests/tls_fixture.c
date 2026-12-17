/* Local socket pair only. All trust anchors are disposable test inputs. */
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <string.h>
#include "../tls/client.h"
#include "../common/http.h"

unsigned char test_roots[8192];
unsigned test_length;
int q9_seed(unsigned char *p,unsigned n) { arc4random_buf(p,n);return 0; }
int transport_read(int fd,void *p,unsigned n) { return (int)read(fd,p,n); }
int transport_write(int fd,const void *p,unsigned n) { return (int)write(fd,p,n); }
static int fetch(void *ctx,uint8_t *p,unsigned n)
{
    (void)ctx;
    return tls_recv(p,n);
}
static int verify(void *ctx,const uint8_t *p,unsigned n)
{
    unsigned *at=ctx;
    for(unsigned i=0;i<n;i++)
        if(p[i]!=(uint8_t)((*at)++)) return -1;
    return 0;
}
int main(int argc,char **argv)
{
    if(argc!=3) return 2;
    FILE *f=fopen(argv[1],"rb");
    if(!f) return 2;
    test_length=fread(test_roots,1,sizeof test_roots,f);
    fclose(f);
    if(tls_start(0,argv[2])) return 1;
    unsigned at=0;
    struct http_reader reader={.read=fetch,.write=verify,.context=&at};
    int ok=tls_send("hi",2)==2 && !http_response(&reader) && at==65539;
    tls_stop();
    return ok?0:3;
}
