#include <assert.h>
#include <stdio.h>
#include "../../../../../driver/usb/pi400/dwc2_compat.h"
int main(void)
{
    uint32_t registers[1024]={0};
    assert(!q9_dwc2_prime_ep0(registers));assert(!registers[0xb00/4]);
    registers[0x40/4]=0x4f54280a;registers[0x08/4]=1U<<5;
    assert(!q9_dwc2_prime_ep0(registers));assert(!registers[0xb00/4]);
    registers[0x08/4]=1;registers[0xb00/4]=3U|(1U<<21)|(1U<<27)|(1U<<30);
    registers[0x900/4]=registers[0xb00/4];
    assert(q9_dwc2_prime_ep0(registers));
    assert(registers[0xb10/4]==0x60080040);
    assert(registers[0xb00/4]==0x84008000);
    assert(registers[0x900/4]==0x8000);
    assert(registers[0x08/4]==1);
    puts("DWC2 EP0 compatibility: core/mode guards, setup sizing, activation and stale control flags passed");
}
