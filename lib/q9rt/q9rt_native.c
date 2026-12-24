/* Native Q9A bindings for the shared user runtime. */
#include "abi.h"
#include <programs/user.h>
#include "q9scf_options.h"
#include "q9rt.h"
#include "q9readln.h"
#include "perr.h"
#include "q9sock.h"
#include "q9wifi_profile.h"
#include "q9wifi_files.h"
static unsigned status_size(unsigned code)
{
    if(code==Q9A_SS_BLOCK_REPORT) return sizeof(struct q9_block_report);
    if(code==Q9A_SS_PATHOPT) return sizeof(struct q9a_scf_path_options);
    if(code==Q9_SS_WIFI_CHUNK) return sizeof(struct q9_wifi_chunk);
    if(code==Q9A_SS_RENAME) return sizeof(struct q9a_rename);
    return code==Q9_SS_WIFI_PROFILE?Q9_PROFILE_SIZE:q9_sock_size(code);
}

int32_t q9_power(uint32_t operation)
{ return (int32_t)call(Q9A_POWER,operation,0).value; }
int32_t q9_open(const char *name, uint16_t mode)
{ return (int32_t)call(Q9A_I_OPEN,(uintptr_t)name,mode).value; }
int32_t q9_create(const char *name, uint16_t mode, uint32_t perm)
{ return (int32_t)call4(Q9A_I_CREATE,(uintptr_t)name,mode,perm,0).value; }
int32_t q9_close(uint32_t path)
{ return (int32_t)call(Q9A_I_CLOSE,path,0).value; }
int32_t q9_dup(uint32_t path)
{ return (int32_t)call(Q9A_I_DUP,path,0).value; }
int32_t q9_read(uint32_t path, void *buffer, uint32_t count)
{ return (int32_t)call3(Q9A_I_READ,path,(uintptr_t)buffer,count).value; }
static void prompt_intercept(uint32_t code, uint32_t pending)
{ (void)code; (void)pending; }

static void prompt_handler(int enable)
{ intercept(enable ? prompt_intercept : 0); }

int32_t q9_ready(uint32_t path)
{ return (int32_t)call(Q9A_I_GETSTT, path, Q9A_SS_READY).value; }

int32_t q9_getstat(uint32_t path, uint16_t code, void *param)
{
    if (code == Q9A_SS_SIZE || code == Q9A_SS_WSIZE || code == Q9A_SS_READY) {
        struct result r = call(Q9A_I_GETSTT, path, code);
        if (r.value < 0) return (int32_t)r.value;
        if (param) *(uint32_t *)param = (uint32_t)r.value;
        return 0;
    }
    return (int32_t)call4(Q9A_I_GETSTT, path, code, (uintptr_t)param, status_size(code)).value;
}

int32_t q9_setstat(uint32_t path,uint16_t code,const void *param)
{
    return (int32_t)call4(Q9A_I_SETSTT,path,code,(uintptr_t)param,status_size(code)).value;
}

int32_t q9_readkey(uint32_t path, void *buf, uint32_t count)
{
    prompt_handler(1);
    int32_t n = q9_read(path,buf,count);
    prompt_handler(0);
    return n;
}

int32_t q9_readedit(uint32_t path, struct q9_line *line)
{
    prompt_handler(1);
    int32_t n = (int32_t)call4(Q9A_I_READLN,path,(uintptr_t)line,sizeof(*line),Q9_READLN_EDIT).value;
    prompt_handler(0);
    return n;
}

int32_t q9_readprompt(uint32_t path, void *buf, uint32_t count)
{
    prompt_handler(1);
    int32_t n = q9_readln(path,buf,count);
    prompt_handler(0);
    return n;
}

int32_t q9_getcwd(char *buf, uint32_t size)
{
    struct q9a_directories dirs;
    struct result r;
    uint32_t i;

    if (!buf || size == 0U)
        return -(int32_t)Q9_ERR_BNAM;
    r = call(Q9A_DIRECTORIES, (uintptr_t)&dirs, 0);
    if (r.value < 0)
        return (int32_t)r.value;
    for (i = 0U; i + 1U < size && dirs.data[i] != '\0'; ++i)
        buf[i] = dirs.data[i];
    buf[i] = '\0';
    return 0;
}

int32_t q9_readln(uint32_t path, void *buffer, uint32_t count)
{ return (int32_t)call3(Q9A_I_READLN,path,(uintptr_t)buffer,count).value; }
int32_t q9_write(uint32_t path, const void *buffer, uint32_t count)
{ return (int32_t)call3(Q9A_I_WRITE,path,(uintptr_t)buffer,count).value; }
int32_t q9_perr(uint32_t path,uint32_t error)
{ return q9_native_perr(path, error); }
int32_t q9_writln(uint32_t path, const void *buffer, uint32_t count)
{ return (int32_t)call3(Q9A_I_WRITLN,path,(uintptr_t)buffer,count).value; }
int32_t q9_seek(uint32_t path, uint32_t position)
{ return (int32_t)call(Q9A_I_SEEK,path,position).value; }
int32_t q9_chgdir(const char *name, uint16_t mode)
{ return (int32_t)call(Q9A_I_CHDIR,(uintptr_t)name,mode).value; }
int32_t q9_delete(const char *name, uint16_t mode)
{ return (int32_t)call(Q9A_I_DELETE,(uintptr_t)name,mode).value; }
int32_t q9_makdir(const char *name, uint16_t mode, uint32_t perm)
{ return (int32_t)call4(Q9A_I_MAKDIR,(uintptr_t)name,mode,perm,0).value; }
int32_t q9_getopt(uint32_t path, char *buffer)
{
    struct q9a_scf_path_options options;
    struct result result=call4(Q9A_I_GETSTT,path,Q9A_SS_PATHOPT,
                               (uintptr_t)&options,sizeof(options));
    if(result.value>=0 && buffer) {
        const uint8_t *source=(const uint8_t *)&options;
        for(unsigned i=0;i<sizeof options;i++) buffer[i]=(char)source[i];
    }
    return (int32_t)result.value;
}
int32_t q9_setopt(uint32_t path,char *buffer)
{
    if(!buffer) return -(int32_t)Q9_ERR_BNAM;
    return (int32_t)call4(Q9A_I_SETSTT,path,Q9A_SS_PATHOPT,
                           (uintptr_t)buffer,sizeof(struct q9a_scf_path_options)).value;
}
int32_t q9_fork(const char *name, const char *params, uint32_t size, uint16_t paths)
{
    struct q9a_fork_request request={.mod_name=(uintptr_t)name,.params=(uintptr_t)params,
        .param_size=size,.path_count=paths};
    return (int32_t)call(Q9A_FORK,(uintptr_t)&request,0).value;
}
int32_t q9_link(const char *name,uint16_t type,const void **head)
{
    struct result result=call(Q9A_LINK,(uintptr_t)name,type);
    if(result.value<0) return (int32_t)result.value;
    if(head) *head=(const void *)(uintptr_t)result.value;
    return 0;
}
int q9_streq(const char *a,const char *b)
{
    while(*a && *a==*b) { ++a;++b; }
    return *a==*b;
}
int32_t q9_load_module(const char *name, uint32_t mode, const void **head)
{
    struct result result=call(Q9A_LOAD,(uintptr_t)name,mode);
    if (result.value<0) return (int32_t)result.value;
    if (head) *head=(const void *)(uintptr_t)result.value;
    return 0;
}
int32_t q9_unlink(const void *head)
{ return (int32_t)call(Q9A_UNLINK,(uintptr_t)head,0).value; }
int32_t q9_fork_load(const char *name, const char *args, uint32_t length, uint16_t paths)
{
    int32_t pid=q9_fork(name,args,length,paths);
    if (pid == -(int32_t)Q9_ERR_MNF) {
        const void *head=0;
        int32_t error=q9_load_module(name,Q9_EXEC|Q9_READ,&head);
        if (error) return error;
        pid=q9_fork(name,args,length,paths);
        (void)q9_unlink(head);
    }
    return pid;
}
int32_t q9_wait(uint32_t *status)
{
    struct result result=call(Q9A_WAIT,0,0);
    if (status) *status=(uint32_t)result.extra;
    return (int32_t)result.value;
}
int32_t q9_sleep(uint32_t ticks)
{ return (int32_t)call(Q9A_SLEEP,ticks,0).value; }
int32_t q9_send(uint32_t pid, uint32_t signal)
{ return (int32_t)call(Q9A_SEND,pid,signal?signal:Q9A_S_KILL).value; }
void q9_exit(uint32_t status)
{ (void)call(Q9A_EXIT,status,0); __builtin_unreachable(); }
uint32_t q9_strlen(const char *text)
{ uint32_t length=0; while (text[length]) ++length; return length; }
int q9_strieq(const char *left, const char *right)
{
    while (*left && *right) {
        unsigned char a=(unsigned char)*left++, b=(unsigned char)*right++;
        if (a>='A' && a<='Z') a=(unsigned char)(a+('a'-'A'));
        if (b>='A' && b<='Z') b=(unsigned char)(b+('a'-'A'));
        if (a!=b) return 0;
    }
    return *left==*right;
}
void q9_puts(uint32_t path, const char *text)
{ (void)q9_write(path,text,q9_strlen(text)); }
void q9_putln(uint32_t path, const char *text)
{ static const char newline[]="\r\n"; q9_puts(path,text); (void)q9_write(path,newline,2); }
void q9_putu32(uint32_t path, uint32_t value)
{
    char digits[10]; unsigned int n=0;
    do { digits[n++]=(char)('0'+value%10U); value/=10U; } while (value);
    while (n) (void)q9_write(path,&digits[--n],1);
}
int q9_is_system_user(void)
{
    struct q9a_identity id;
    return call(Q9A_ID,(uintptr_t)&id,0).value>=0 && !id.owner;
}
