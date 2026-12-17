#include <wolfssl/ssl.h>
#include "client.h"
#include <string.h>
#ifndef Q9_TLS_HOST_TEST
#include "../common/entropy.h"
static const void *driver,*descriptor;
time_t q9_tls_time(time_t *out)
{
    uint32_t seconds=0;
    if(q9_time(&seconds,NULL)<0) seconds=0;
    if(out) *out=seconds;
    return seconds;
}
#endif

/* The caller provides bounded socket transfers. Keep crypto heap
 * pointers out of the user's I/O calls. */
extern int transport_read(int,void *,unsigned);
extern int transport_write(int,const void *,unsigned);
#ifdef Q9_TLS_HOST_TEST
extern unsigned char test_roots[];
extern unsigned test_length;
#define roots_start test_roots
#define ROOTS_SIZE test_length
#else
extern const unsigned char roots_start[],roots_end[];
#define ROOTS_SIZE (roots_end-roots_start)
#endif
static unsigned char block[440];
static int channel;
static WOLFSSL_CTX *context;
static WOLFSSL *session;
static int receive_record(WOLFSSL *ssl,char *buf,int len,void *ctx)
{
    (void)ssl;(void)ctx;
    if(len<=0) return WOLFSSL_CBIO_ERR_GENERAL;
    unsigned n=(unsigned)len<sizeof block?(unsigned)len:sizeof block;
    int rc=transport_read(channel,block,n);
    if(rc<=0) return WOLFSSL_CBIO_ERR_CONN_CLOSE;
    memcpy(buf,block,rc);
    return rc;
}
static int send_record(WOLFSSL *ssl,char *buf,int len,void *ctx)
{
    (void)ssl;(void)ctx;
    if(len<=0) return WOLFSSL_CBIO_ERR_GENERAL;
    unsigned n=(unsigned)len<sizeof block?(unsigned)len:sizeof block;
    memcpy(block,buf,n);
    int rc=transport_write(channel,block,n);
    return rc>0?rc:WOLFSSL_CBIO_ERR_GENERAL;
}
void tls_stop(void)
{
    if(session) wolfSSL_free(session);
    if(context) wolfSSL_CTX_free(context);
    session=NULL;context=NULL;
    wolfSSL_Cleanup();
#ifndef Q9_TLS_HOST_TEST
    if(descriptor) q9_unlink(descriptor);
    if(driver) q9_unlink(driver);
    driver=descriptor=NULL;
#endif
}
int tls_start(int fd,const char *host)
{
    channel=fd;
#ifndef Q9_TLS_HOST_TEST
    if(q9_tls_time(NULL)<1704067200) return -2;
    if(require(Q9_RNG_DRIVER,"/dd/MODULES/" Q9_RNG_DRIVER,0xe01,&driver) ||
       require("rng","/dd/MODULES/rng",0xf00,&descriptor)) {
        if(driver) q9_unlink(driver);
        driver=NULL;
        return -3;
    }
#endif
    if(wolfSSL_Init()!=WOLFSSL_SUCCESS) goto fail;
    context=wolfSSL_CTX_new(wolfTLS_client_method());
    if(!context) goto fail;
    wolfSSL_CTX_set_verify(context,WOLFSSL_VERIFY_PEER,NULL);
    const unsigned char *ca=roots_start;
    size_t left=ROOTS_SIZE;
    unsigned trusted=0;
    while(left) {
        if(left<2) goto fail;
        unsigned n=((unsigned)ca[0]<<8)|ca[1];
        ca+=2;left-=2;
        if(!n || n>left) goto fail;
        /* A bundle can contain expired anchors. Only use accepted roots. */
        if(wolfSSL_CTX_load_verify_buffer(context,ca,n,WOLFSSL_FILETYPE_ASN1)
           ==WOLFSSL_SUCCESS) trusted++;
        ca+=n;left-=n;
    }
    if(!trusted) goto fail;
    wolfSSL_CTX_SetIORecv(context,receive_record);
    wolfSSL_CTX_SetIOSend(context,send_record);
    session=wolfSSL_new(context);
    if(!session || wolfSSL_check_domain_name(session,host)!=WOLFSSL_SUCCESS ||
       wolfSSL_UseSNI(session,WOLFSSL_SNI_HOST_NAME,host,(unsigned short)strlen(host))!=WOLFSSL_SUCCESS ||
       wolfSSL_connect(session)!=WOLFSSL_SUCCESS) goto fail;
    return 0;
fail:
    tls_stop();
    return -1;
}
int tls_recv(void *buffer,unsigned length)
{
    int rc=wolfSSL_read(session,buffer,length);
    if(rc>0) return rc;
    return wolfSSL_get_error(session,rc)==WOLFSSL_ERROR_ZERO_RETURN?0:-1;
}
int tls_send(const void *buffer,unsigned length)
{ return wolfSSL_write(session,buffer,length); }
