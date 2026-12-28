/* One native-width file operation. Buffer ownership stays with the caller. */
#ifndef Q9_FILE_JOB_H
#define Q9_FILE_JOB_H
#include "q9driver.h"
#define Q9_LOCAL_MANAGER_ABI 2U
struct q9_local_manager_config {
    uint32_t abi;
    struct q9a_driver_instance driver;
    /* Synchronous FILE_JOB only. Returns a same-device path plus one, or zero. */
    void *context;
    unsigned (*resolve)(void *,unsigned);
};
#include <stddef.h>
#include <stdint.h>
enum q9a_remote_operation { Q9R_OPEN,Q9R_CLOSE,Q9R_READ,Q9R_READLN,Q9R_WRITE,Q9R_WRITLN,
    Q9R_CLOSE_MASK,Q9R_SEEK,Q9R_STATUS,Q9R_INFO,Q9R_DESCRIPTOR,Q9R_REMOVE,Q9R_MKDIR,Q9R_SETSTAT };
struct q9a_rfm_job {
    struct q9a_rfm_job *next;
    uint64_t token;
    uint32_t operation,path,mode,count,argument,permissions,initial_size,value;
    int result; unsigned int done;
    /* Optional pathname and payload follow the job in the same allocation. */
    char *name;size_t name_size;
    unsigned char *data;size_t data_size;
    /* Owner (group.user) of the calling process; group 0 is the superuser. */
    uint32_t owner;
};
#endif
