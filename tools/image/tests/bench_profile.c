/* Portable parser test with synthetic input on stdin. Never reads a mounted card. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "q9wifi_profile.h"

static void seal(uint8_t *f)
{
    uint32_t crc=q9_crc32(f,Q9_PROFILE_SIZE-4);
    for(unsigned i=0;i<4;i++) f[Q9_PROFILE_SIZE-4+i]=crc>>(8*i);
}

int main(void)
{
    /* Public WPA2 derivation test vector, independent of any bench network. */
    const uint8_t expected[32]={
        0xf4,0x2c,0x6f,0xc5,0x2d,0xf0,0xeb,0xef,0x9e,0xbb,0x4b,0x90,0xb3,0x8a,0x5f,0x90,
        0x2e,0x83,0xfe,0x1b,0x13,0x5a,0x70,0xe2,0x3a,0xed,0x76,0x2e,0x97,0x10,0xa1,0x2e};
    uint8_t frame[Q9_PROFILE_SIZE],copy[Q9_PROFILE_SIZE];
    assert(fread(frame,1,sizeof frame,stdin)==sizeof frame && getchar()==EOF);
    assert(!memcmp(frame+41,expected,32));
    struct q9_wifi_join join,empty={0};
    for(unsigned i=0;i<sizeof frame;i++) {
        memcpy(copy,frame,sizeof frame);
        copy[i]^=1;
        assert(!q9_profile_unpack(&join,copy,sizeof copy));
        assert(!memcmp(&join,&empty,sizeof join));
        assert(!memcmp(copy,(uint8_t[Q9_PROFILE_SIZE]){0},sizeof copy));
        memcpy(copy,frame,sizeof frame);
        assert(!q9_profile_unpack(&join,copy,i));
    }
    memcpy(copy,frame,sizeof frame);
    assert(q9_profile_unpack(&join,copy,sizeof copy));
    assert(join.binary_pmk && join.key_len==32 && join.ssid_len==4);
    assert(!memcmp(join.key,expected,32));
    assert(!memcmp(copy,(uint8_t[Q9_PROFILE_SIZE]){0},sizeof copy));
    frame[8]=33;seal(frame);
    assert(!q9_profile_unpack(&join,frame,sizeof frame));
    assert(!memcmp(&join,&empty,sizeof join));
    puts("PASS synthetic PMK, framing, rejection and clearing");
}
