#include <stdio.h>
#include <assert.h>
#include "net_install.h"
#include <string.h>
uint32_t q9_strlen(const char *s){return strlen(s);}
static uint8_t base[Q9_BOOT_LIMIT],legacy[Q9_BOOT_LIMIT];
int main(void){
 unsigned n=fread(base,1,sizeof base,stdin),m=0,skipped=0;
 assert(n && n<sizeof base && layout(base,n,base,n,0));
 for(unsigned pos=0;pos<n;) {
    unsigned size=q9_boot_module(base+pos,n-pos,Q9X_MODULE_SYNC);
    assert(size);
    if(named(base+pos,size,"pkman",0xd01)) skipped=6;
    if(skipped) skipped--;
    else {memcpy(legacy+m,base+pos,size);m+=size;}
    pos+=size;
 }
 assert(m<n && layout(base,n,legacy,m,1));
 assert(!layout(base,n,legacy,m,0) && !layout(legacy,m,base,n,1));
 assert(!layout(base,n-1,base,n,1) && !layout(base,n,base,n-1,0));
 base[n-6]^=1;
 assert(!layout(base,n,legacy,m,1));
 puts("PASS migration policy, bad CRC, truncation and reverse migration");
}
