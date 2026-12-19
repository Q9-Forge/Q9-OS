#ifndef Q9_EXPAND_H
#define Q9_EXPAND_H
#include "q9endian.h"
/* One length-delimited LZ4 block, decoded only into the fixed workspace. */
static inline int q9_expand(const uint8_t *packed,uint8_t *data,unsigned n,unsigned size)
{
    unsigned in=0,out=0;
    while(in<n) {
        unsigned tag=packed[in++],len=tag>>4;
        if(len==15) {
            unsigned x;
            do { if(in==n) return -1; x=packed[in++];len+=x; } while(x==255);
        }
        if(len>n-in || len>size-out) return -1;
        memcpy(data+out,packed+in,len);
        out+=len;in+=len;
        if(in==n) break;
        if(n-in<2) return -1;
        unsigned back=q9_getle16(packed,in);
        in+=2;
        if(!back || back>out) return -1;
        len=tag&15;
        if(len==15) {
            unsigned x;
            do { if(in==n) return -1; x=packed[in++];len+=x; } while(x==255);
        }
        len+=4;
        if(len>size-out) return -1;
        while(len--) { data[out]=data[out-back];out++; }
    }
    return out==size?0:-1;
}
#endif
