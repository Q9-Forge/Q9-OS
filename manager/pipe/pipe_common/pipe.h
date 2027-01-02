/* CPU-neutral private-state PIPEMAN interface. No process or register layouts. */
#ifndef Q9_PIPE_H
#define Q9_PIPE_H
#include <stdint.h>
#include <stddef.h>
#define Q9_PIPE_ABI 1U
/* Init capacity flag indicating that the output includes discard_unused. */
#define Q9_PIPE_WANT_DISCARD (1U<<31)
#define Q9_PIPE_STATE_SIZE (sizeof(void *) == 4 ? 2400U : 8192U)
#define Q9_PIPE_PATHS 64U
#define Q9_PIPE_NAME 28U
#define Q9_PIPE_AGAIN (-256)
enum { Q9P_READ,Q9P_READLN,Q9P_WRITE,Q9P_WRITLN };
struct q9_pipe_job {
    struct q9_pipe_job *next;
    uint64_t token;
    uint32_t pid,path,operation,count,progress,waiting,done;
    int32_t result;
    unsigned char *data;
};
struct q9_pipe_services { void *(*allocate)(size_t);void (*release)(void *,size_t); };
struct q9_pipe_ops {
    uint32_t abi;
    int (*open)(void *,const char *,uint32_t,uint32_t *);
    int (*reference)(void *,uint32_t,int);
    int (*close)(void *,uint32_t);
    int (*remove)(void *,const char *);
    void (*submit)(void *,struct q9_pipe_job *);
    void (*cancel)(void *,struct q9_pipe_job *);
    void (*poll)(void *);
    int (*status)(void *,uint32_t,uint32_t,uint32_t,uint32_t,uint32_t);
    int (*notification)(void *,uint32_t *,uint32_t *);
    void (*exit)(void *,uint32_t);
    int (*info)(void *,uint32_t,uint32_t,unsigned char [256]);
    /* Optional for older resident managers. Called only after the last path closes. */
    void (*discard_unused)(void *);
};
typedef int (*q9_pipe_init_fn)(void *,size_t,uint32_t,const struct q9_pipe_services *,struct q9_pipe_ops *);
int q9_pipe_init(void *,size_t,uint32_t,const struct q9_pipe_services *,struct q9_pipe_ops *);
/* Synchronous callers may sleep only after the job has been unlinked. */
/* A binding whose I/O manager counts the images of a path itself (Q9_PD_LAST_CLOSE: no dup and
 * no close callback until the last image goes) sets that count before every request. */
int q9_pipe_users(void *, uint32_t path, uint32_t count);
int q9_pipe_try(void *, struct q9_pipe_job *);
void q9_pipe_discard_unused(void *);
#endif
