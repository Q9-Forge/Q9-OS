#pragma once
#include <stdint.h>
#include <stddef.h>

/* SHA-256 for a bounded, contiguous module image. */
static inline uint32_t q9_ror32(uint32_t x, unsigned n)
{ return (x>>n)|(x<<(32-n)); }

static inline void q9_sha256(const uint8_t *src,uint32_t size,uint8_t digest[32])
{
    static const uint32_t k[64]={
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    uint32_t v[8]={0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    uint64_t padded=((uint64_t)size+72)&~UINT64_C(63);
    for(uint64_t at=0;at<padded;at+=64) {
        uint32_t w[64]={0};
        for(unsigned i=0;i<64;i++) {
            uint64_t j=at+i;
            uint8_t x=j<size?src[j]:j==size?128:j>=padded-8?
                (uint8_t)(((uint64_t)size*8)>>(8*(63-i))):0;
            w[i/4]=(w[i/4]<<8)|x;
        }
        for(unsigned i=16;i<64;i++) {
            uint32_t x=w[i-15],y=w[i-2];
            w[i]=w[i-16]+(q9_ror32(x,7)^q9_ror32(x,18)^(x>>3))+w[i-7]+
                (q9_ror32(y,17)^q9_ror32(y,19)^(y>>10));
        }
        uint32_t a=v[0],b=v[1],c=v[2],d=v[3],e=v[4],f=v[5],g=v[6],h=v[7];
        for(unsigned i=0;i<64;i++) {
            uint32_t t=h+(q9_ror32(e,6)^q9_ror32(e,11)^q9_ror32(e,25))+
                ((e&f)^(~e&g))+k[i]+w[i];
            uint32_t u=(q9_ror32(a,2)^q9_ror32(a,13)^q9_ror32(a,22))+((a&b)^(a&c)^(b&c));
            h=g;g=f;f=e;e=d+t;d=c;c=b;b=a;a=t+u;
        }
        v[0]+=a;v[1]+=b;v[2]+=c;v[3]+=d;v[4]+=e;v[5]+=f;v[6]+=g;v[7]+=h;
    }
    for(unsigned i=0;i<32;i++) digest[i]=(uint8_t)(v[i/4]>>(24-8*(i%4)));
}
