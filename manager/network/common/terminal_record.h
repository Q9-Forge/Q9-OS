#pragma once
#include "q9sha256.h"
#include "q9sock.h"

/* Authenticated, plaintext bench records. Both endpoints use the fresh
 * serial pairing key only for this run. The high channel bit is the
 * direction. Each session has independent, strictly increasing counters. */
enum { TERM_OPEN=1,TERM_DATA,TERM_CLOSE,TERM_HEADER=8,TERM_TAG=32,
       TERM_LIMIT=400,TERM_MAX=TERM_HEADER+TERM_LIMIT+TERM_TAG };
static inline void term_clear(void *dst,unsigned size)
{
    volatile uint8_t *p=dst;
    while(size--) *p++=0;
}
static inline void term_hmac(const uint8_t key[32],const uint8_t *data,
                             unsigned n,uint8_t out[32])
{
    uint8_t block[64+TERM_HEADER+TERM_LIMIT];
    for(unsigned i=0;i<64;i++) block[i]=0x36^(i<32?key[i]:0);
    for(unsigned i=0;i<n;i++) block[64+i]=data[i];
    q9_sha256(block,64+n,block+64);
    for(unsigned i=0;i<64;i++) block[i]^=0x36^0x5c;
    q9_sha256(block,96,out);
    term_clear(block,sizeof block);
}
static inline unsigned term_size(const uint8_t *p)
{
    unsigned n=q9_be_get(p+6,2);
    if(n>TERM_LIMIT || (p[1]==TERM_DATA?!n:n!=0) ||
       p[1]<TERM_OPEN || p[1]>TERM_CLOSE) return 0;
    return TERM_HEADER+n+TERM_TAG;
}
static inline unsigned term_seal(const uint8_t key[32],uint8_t *p,unsigned channel,
                                 unsigned kind,uint32_t seq,unsigned n)
{
    if(n>TERM_LIMIT || seq==UINT32_MAX) return 0;
    p[0]=channel;p[1]=kind;
    q9_be_put(p+2,4,seq);q9_be_put(p+6,2,n);
    unsigned size=term_size(p);
    if(size) term_hmac(key,p,size-TERM_TAG,p+size-TERM_TAG);
    return size;
}
static inline int term_valid(const uint8_t key[32],const uint8_t *p,unsigned size,
                             unsigned channel,uint32_t seq)
{
    if(size<TERM_HEADER+TERM_TAG || term_size(p)!=size || p[0]!=channel ||
       seq==UINT32_MAX || q9_be_get(p+2,4)!=seq) return 0;
    uint8_t tag[32];
    term_hmac(key,p,size-TERM_TAG,tag);
    unsigned diff=0;
    for(unsigned i=0;i<32;i++) diff|=tag[i]^p[size-32+i];
    return diff==0;
}
