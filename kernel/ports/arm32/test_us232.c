/* QEMU's virtual FTDI reports a later revision. Exercise the observed
 * US232 descriptor in the test-only host build, without physical I/O. */
#include "tusb.h"
extern bool __real_tuh_descriptor_get_device_local(uint8_t,tusb_desc_device_t *);
bool __wrap_tuh_descriptor_get_device_local(uint8_t addr,tusb_desc_device_t *desc)
{
    if(!__real_tuh_descriptor_get_device_local(addr,desc)) return false;
    if(desc->idVendor==0x0403 && desc->idProduct==0x6001)
        desc->bcdDevice=0x0200;
    return true;
}
