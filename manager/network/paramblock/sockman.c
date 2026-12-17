/* Parameter-block file manager. System path identity survives dup and fork. */
#include "q9io_32.h"
#include "q9fman_32.h"
#include "q9iosvc_32.h"
#include "q9errno.h"
#include "q9path_info.h"
#include "q9endian.h"
#include "q9k_string.h"
#include "../common/socket.h"

extern int sock_request(struct q9_net_job *,void *);
extern uint32_t sock_kcall(void *);
static unsigned local_path(unsigned);
#include "../common/socket_path.h"
struct sock_path {
    Q9_PathCom com;
    struct socket_state socket;
};
_Static_assert(sizeof(struct sock_path)<=192,"sock descriptor size");

/* Resolve a local listener in the caller's table. Never accept an arbitrary
 * system path number supplied by a program. */
static unsigned local_path(unsigned path)
{
    uint8_t b[Q9_IO_GETPD_REPORT_SIZE]={0};
    struct q9a_path_info info={0};
    q9_putle16(b,Q9_PB_CODE,Q9_IO_GETPD);
    q9_putle16(b,Q9_PB_EDITION,Q9_IO_GETPD_REPORT);
    q9_putle32(b,Q9_PB_PARAM_SIZE,sizeof b);
    q9_putle32(b,Q9_IO_GETPD_PATH,path);
    q9_putle32(b,Q9_IO_GETPD_KIND,Q9A_PATH_LOCAL);
    q9_putle32(b,Q9_IO_GETPD_BUFFER,(uintptr_t)&info);
    return sock_kcall(b)?0:info.system;
}
uint32_t sock_dispatch(void *state,unsigned op,uint8_t *b,void *arg)
{
    (void)state;
    if(op==Q9_FM_ATTACH) return ((Q9_DevList *)arg)->pd_size>=sizeof(struct sock_path)?0:Q9_ERR_PARAM;
    if(op==Q9_FM_DETACH || op==Q9_FM_DUP) return 0;
    struct sock_path *p=arg;
    if(op==Q9_FM_OPEN) {
        if(p->com.mode!=3 || !p->com.name || strlen((char *)p->com.name)!=5) return Q9_ERR_BMODE;
        p->com.state|=Q9_PD_LAST_CLOSE;
        p->socket=(struct socket_state){0};
        return 0;
    }
    if(op==Q9_FM_CLOSE) {
        if(!p->com.open_count) socket_close(&p->socket,p->com.id);
        return 0;
    }
    if(op==Q9_FM_READ || op==Q9_FM_WRITE) {
        void *buf=(void *)(uintptr_t)q9_getle32(b,Q9_IO_READ_BUFFER);
        int rc=socket_io(&p->socket,p->com.id,op==Q9_FM_WRITE,buf,q9_getle32(b,Q9_IO_READ_COUNT));
        q9_putle32(b,Q9_IO_READ_COUNT,rc<0?0:rc);
        return rc<0?-rc:0;
    }
    if(op!=Q9_FM_GETSTAT && op!=Q9_FM_SETSTAT) return Q9_ERR_UNKSVC;
    return socket_stat(&p->socket,p->com.id,op==Q9_FM_GETSTAT,q9_getle16(b,Q9_IO_GETSTAT_CODE),
                       (void *)(uintptr_t)q9_getle32(b,Q9_IO_GETSTAT_PARAM));
}
