/* Regression: TinyUSB requires -fno-strict-aliasing for OSAL event copies.
 * With strict aliasing at O2, Clang can treat the dequeued request as zero. */
#include <stdio.h>
#include "tusb.h"
#include "device/dcd.h"
static void irq(bool enabled) { (void)enabled; }
OSAL_QUEUE_DEF(irq,queue,8,dcd_event_t);
static __attribute__((noinline)) int roundtrip(osal_queue_t q) {
    dcd_event_t input={.rhport=0,.event_id=DCD_EVENT_SETUP_RECEIVED};
    input.setup_received.bRequest=5;input.setup_received.wValue=3;
    if(!osal_queue_send(q,&input,true)) return 1;
    dcd_event_t output={0};
    if(!osal_queue_receive(q,&output,0)) return 2;
    return output.event_id!=DCD_EVENT_SETUP_RECEIVED || output.setup_received.bRequest!=5 || output.setup_received.wValue!=3;
}
int main(void) { int result=roundtrip(osal_queue_create(&queue));printf("SET_ADDRESS queue roundtrip: %s\n",result?"FAIL":"PASS");return result; }
