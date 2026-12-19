#pragma once
#include "q9wifi.h"
/* Read the physical USB keyboard directly. No terminal echo, shell
 * history, UART input or timeout into the shell while entering a secret. */
static inline int q9_private_line(uint8_t *p,unsigned min,unsigned max,
                                  int (*key)(void),void (*notice)(const char *))
{
    unsigned n=0;
    for(;;) {
        int c=key();
        if(c<0) continue;
        if(c==27 || c==3) return -1;
        if(c==8 || c==127) { if(n) p[--n]=0;continue; }
        if(c=='\r' || c=='\n') {
            if(!n) continue;
            if(n>=min) return (int)n;
            q9_clear_private(p,max);
            n=0;
            notice("\nToo short. Re-enter this field (hidden):\n");
        } else if(c>=32 && c<=126) {
            if(n<max) p[n++]=(uint8_t)c;
            else {
                q9_clear_private(p,max);
                notice("\nToo long. Press Return to clear.\n");
                for(;;) {
                    c=key();
                    if(c==27 || c==3) return -1;
                    if(c=='\r' || c=='\n') break;
                }
                n=0;
                notice("Re-enter this field (hidden):\n");
            }
        }
    }
}
