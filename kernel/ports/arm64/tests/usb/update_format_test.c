#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../pi400/native/update_format.h"
static void word(unsigned char *p,unsigned v) { for(unsigned i=0;i<4;i++) p[i]=v>>(i*8); }
int main(void) {
    unsigned char h[32]={0},image[64]={0xdf,0x4f,0x03,0xd5};uint32_t size,crc;
    assert(q9_update_crc((const unsigned char *)"123456789",9)==0xcbf43926);
    memcpy(h,"Q9PIUPD1",8);word(h+8,1);word(h+12,400);word(h+16,64);
    word(h+20,q9_update_crc(image,64));word(h+24,Q9_UPDATE_DEST);word(h+28,Q9_UPDATE_DEST);
    assert(q9_update_header(h,&size,&crc) && size==64);
    assert(q9_update_image(image,size,crc));
    image[63]^=1;assert(!q9_update_image(image,size,crc));image[63]^=1;
    assert(!q9_update_image(image,63,crc));
    image[0]=0;assert(!q9_update_image(image,size,q9_update_crc(image,size)));
    for(unsigned i=0;i<32;i++) if(i<16 || i>=24) { h[i]^=1;assert(!q9_update_header(h,&size,&crc));h[i]^=1; }
    word(h+16,Q9_UPDATE_LIMIT+1);assert(!q9_update_header(h,&size,&crc));
    word(h+16,0);assert(!q9_update_header(h,&size,&crc));
    puts("Update format: CRC vector, corrupt image, entry, board, version, addresses and size limits passed");
}
