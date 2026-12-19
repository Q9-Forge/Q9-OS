#include <assert.h>
#include <stdio.h>
#include "q9query_wait.h"
#include "sleep.h"

static unsigned elapsed;
int32_t q9_sleep(uint32_t request)
{
    uint64_t delay=q9a_sleep_delay(request,100);
    assert(delay>0 && delay<100);
    elapsed+=(unsigned)delay*10;
    return 0;
}
static void delayed(unsigned ms)
{
    elapsed=0;
    for(unsigned i=0;elapsed<ms;i++) assert(q9_query_wait(Q9_PING_PENDING,i));
    unsigned end=elapsed;
    assert(!q9_query_wait(Q9_PING_DONE,0));
    assert(!q9_query_wait(Q9_PING_TIMEOUT,0));
    assert(!q9_query_wait(Q9_PING_OFFLINE,0));
    assert(elapsed==end);
}
int main(void)
{
    assert(!q9a_sleep_delay(1,100));
    delayed(50);
    delayed(24000);
    elapsed=0;
    unsigned i=0;
    while(q9_query_wait(Q9_PING_PENDING,i++)) assert(i<6000);
    assert(elapsed>24000 && elapsed<60000);
    puts("PASS delayed network replies, resolver retries and bounded native wait");
}
