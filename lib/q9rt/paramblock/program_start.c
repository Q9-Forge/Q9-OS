#include "q9rt.h"
extern int q9a_program(const char *);
int32_t q9_main(void *state,const Q9X_ForkParam *p)
{
    char args[1025];
    (void)state;
    unsigned n=p->param_size;
    if(n>=sizeof(args)) return 225;
    if(n) memcpy(args,p->params,n);
    args[n]=0;
    return q9a_program(args);
}
