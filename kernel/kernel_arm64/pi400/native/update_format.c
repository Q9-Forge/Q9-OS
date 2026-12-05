#include "update_format.h"
static uint32_t le32(const unsigned char *p) { return p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24; }
uint32_t q9_update_crc(const unsigned char *p,size_t size)
{
    uint32_t crc=~0U;
    while(size--) { crc^=*p++;for(unsigned i=0;i<8;i++) crc=(crc>>1)^(0xedb88320U & (0U-(crc&1))); }
    return ~crc;
}
int q9_update_header(const unsigned char *p,uint32_t *size,uint32_t *crc)
{
    const char magic[]="Q9PIUPD1";
    for(unsigned i=0;i<8;i++) if(p[i]!=(unsigned char)magic[i]) return 0;
    if(le32(p+8)!=1 || le32(p+12)!=400 || le32(p+24)!=Q9_UPDATE_DEST || le32(p+28)!=Q9_UPDATE_DEST) return 0;
    *size=le32(p+16);*crc=le32(p+20);
    return *size>=64 && *size<=Q9_UPDATE_LIMIT;
}
int q9_update_image(const unsigned char *p,size_t size,uint32_t crc)
{
    /* Native entry starts by masking exceptions (MSR DAIFSet, #15). */
    return size>=64 && size<=Q9_UPDATE_LIMIT && le32(p)==0xd5034fdf && q9_update_crc(p,size)==crc;
}
