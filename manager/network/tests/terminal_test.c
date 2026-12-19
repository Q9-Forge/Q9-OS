#include "../common/terminal_record.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void)
{
    /* Independent Python hmac.digest test vector. */
    const uint8_t expected[32]={
        0x0d,0x11,0x12,0x43,0x77,0xb8,0xd3,0xc6,
        0x0f,0x48,0x8b,0x80,0x52,0x36,0x33,0x7c,
        0x50,0xf9,0xcb,0xaa,0xcf,0x68,0x97,0x14,
        0x71,0x21,0xca,0x34,0xf7,0x02,0x65,0x1d};
    uint8_t key[32],frame[TERM_MAX];
    for(unsigned i=0;i<32;i++) key[i]=i;
    for(unsigned i=0;i<TERM_LIMIT;i++) frame[TERM_HEADER+i]=i;
    unsigned n=term_seal(key,frame,1,TERM_DATA,7,TERM_LIMIT);
    assert(n==sizeof frame && !memcmp(frame+n-32,expected,32));
    assert(term_valid(key,frame,n,1,7));
    assert(!term_valid(key,frame,n,1,8));
    assert(!term_valid(key,frame,n,129,7));
    assert(!term_valid(key,frame,n,0,7));
    for(unsigned i=0;i<n;i++) {
        assert(!term_valid(key,frame,i,1,7));
        frame[i]^=1;
        assert(!term_valid(key,frame,n,1,7));
        frame[i]^=1;
    }
    assert(!term_seal(key,frame,1,TERM_OPEN,0,1));
    assert(!term_seal(key,frame,1,TERM_DATA,0,TERM_LIMIT+1));
    assert(!term_seal(key,frame,1,TERM_DATA,UINT32_MAX,1));
    assert(!term_seal(key,frame,1,TERM_DATA,0,0));
    n=term_seal(key,frame,1,TERM_OPEN,0,0);
    key[31]^=1;
    assert(!term_valid(key,frame,n,1,0));
    puts("PASS signed terminal records, replay, direction, key, length and bit changes");
}
