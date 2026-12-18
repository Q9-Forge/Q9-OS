#include <stdint.h>
#include "q9k_svcnum.h"

struct q9_net_job;
extern uint32_t sock_kcall(void *);

/* Only the system-state sockman can submit a job by address. */
int sock_request(struct q9_net_job *job,void *param)
{
    uint32_t pb[6]={Q9_SVC_Q9_SOCKET | (Q9X_SVC_EDITION<<16),0,sizeof pb,
                    (uintptr_t)job,(uintptr_t)param,0};
    return sock_kcall(pb) ? -1 : (int)pb[5];
}
