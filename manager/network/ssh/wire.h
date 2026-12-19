#pragma once
#include <wolfssh/ssh.h>
static unsigned get(const byte *p)
{
    return (unsigned)p[0]<<24 | (unsigned)p[1]<<16 | (unsigned)p[2]<<8 | p[3];
}
static void put(byte *p,unsigned v)
{
    p[0]=v>>24;p[1]=v>>16;p[2]=v>>8;p[3]=v;
}
