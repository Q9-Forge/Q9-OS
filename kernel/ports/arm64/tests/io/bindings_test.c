/* Execute packaged SCF, multiplexer and maintenance modules under IOMan.
 * Device names are deliberately unrelated to the Pi drivers. */
#include "abi.h"
#include "io.h"
#include "descriptor_instance.h"
#include "drivers/profile.h"
#include "../../../../../manager/pipe/pipe_common/pipe.h"
extern unsigned char descriptor_module[],descriptor_end[],scf_module[],scf_end[],mux_module[],mux_end[],control_module[],control_end[];
extern int q9a_ioman_start(void *,size_t,const struct q9a_io_dependencies *,struct q9a_io_ops *);
static unsigned char io_state[Q9A_IO_STATE_SIZE] __attribute__((aligned(16)));
static unsigned char heap[6*1024*1024] __attribute__((aligned(4096)));
static unsigned char control_data[4096] __attribute__((aligned(4096)));
static size_t used, live, fail_size;
static unsigned pipe_refs, manager_refs, scf_refs, char_refs;
static unsigned starts[3],reads[3],writes[3],statuses,instances;
static int injected;
static uint64_t input_ceiling;
static Q9X_ModuleInfo desc_info,scf_info,mux_info,control_info;
#include "../../../../../driver/video/winman/window.h"
#define MODULE(name) extern unsigned char name##_module[],name##_end[]
MODULE(pipe); MODULE(pipeman); MODULE(winman); MODULE(term); MODULE(t0); MODULE(w); MODULE(w2); MODULE(w3); MODULE(w4);
#define EXTRA_DEVICES(X) X(w5) X(w6) X(w7)
#define DECLARE(n) MODULE(n);
EXTRA_DEVICES(DECLARE)
static int extras;
static unsigned char wm_data[4*1024*1024] __attribute__((aligned(4096)));
static Q9X_ModuleInfo wm_info;
static unsigned frames, raster_color;
static int event=-1;
static unsigned char fake_images[3][96];
static void *allocate(size_t size)
{ if(fail_size && size==fail_size) return 0;size=(size+15)&~(size_t)15;if(size>sizeof(heap)-used) return 0;void *p=heap+used;used+=size;live+=size;return p; }
static void release(void *p,size_t size) {if(p) live-=(size+15)&~(size_t)15;}
static int equal(const char *a,const char *b) {while(*a && *a==*b) {a++;b++;}return *a==*b;}
static int64_t fake(void *ctx,uint64_t op,uintptr_t a,uintptr_t b)
{
    unsigned n=(unsigned)(uintptr_t)ctx-1;(void)b;
    if(op==Q9D_START) {starts[n]++;return ((struct q9a_driver_services *)a)->abi==Q9A_DRIVER_ABI?0:-1;}
    if(op==Q9D_GRID && n==1) return a==80 ? (24<<16)|80 : (48<<16)|128;
    if(op==Q9D_RASTER && n==1) {
        const struct wm_raster *r=(void *)a;
        if(b!=sizeof(*r)) return -1;
        raster_color=r->palette[r->pixels[0]];
        return 0;
    }
    if(op==Q9D_BLIT && n==1) {
        const struct wm_span *s=(void *)a;
        if(b!=sizeof(*s) || s->x+s->count>128 || s->y>=48) return -1;
        frames++;return 0;
    }
    if(op==Q9D_READ && n==0 && event>=0) {int c=event;event=-1;return c;}
    if(op==Q9D_READ && n==0 && injected) { int c=injected; injected=0; return c; }
    if(op==Q9D_READ) return reads[n]++? -1:n==0?'k':'u';
    if(op==Q9D_WRITE) {writes[n]++;return 0;}
    if(op==Q9D_STATUS) {statuses++;unsigned char *p=(void *)a;for(size_t i=0;i<b;i++) p[i]=0;return 0;}
    if(op==Q9D_STOP) return 0;
    return -1;
}
static struct q9a_module_view view(unsigned char *image,unsigned char *end,Q9X_ModuleInfo *info)
{ return (struct q9a_module_view){image,(size_t)(end-image),info->exec_offset,info->name_offset}; }
static unsigned char instances_data[25][2048];
static unsigned links[25],registered[25];
static int create_descriptor(void *ctx,const struct q9a_module_view *src,
    const struct q9a_instance_request *request,struct q9a_module_view *out)
{
    (void)ctx;
    unsigned port=request->port;
    size_t size=descriptor_instance_size(src,request);
    if(port<8 || port>24 || registered[port] || size>sizeof(instances_data[0])) return -205;
    unsigned char *data=instances_data[port];
    Q9X_ModuleInfo info;
    if(!descriptor_instance_build(data,size,src,request) || Q9X_ValidateModule(data,size,&info) ||
       info.type!=15 || !equal((char *)data+info.name_offset,request->name+1)) return -205;
    *out=view(data,data+size,&info);
    registered[port]=links[port]=1;
    return 0;
}
static int link(void *ctx,const char *name,unsigned type,struct q9a_module_view *out)
{
    (void)ctx;
    if(type==15) {
        for(unsigned n=8;n<=24;n++) if(registered[n]) {
            unsigned char *data=instances_data[n];
            if(equal(name,(char *)data+q9a_read32(data+12))) {
                *out=(struct q9a_module_view){data,q9a_read32(data+4),q9a_read32(data+36),q9a_read32(data+12)};
                ++links[n];return 0;
            }
        }
        struct {const char *name;unsigned char *start,*end;} descriptors[]={
            {"term",term_module,term_end},{"t0",t0_module,t0_end},{"w",w_module,w_end},{"w2",w2_module,w2_end},
            {"w3",w3_module,w3_end},{"w4",w4_module,w4_end},
#define ENTRY(n) {#n,n##_module,n##_end},
            EXTRA_DEVICES(ENTRY)
        };
        for(unsigned i=0;i<sizeof(descriptors)/sizeof(descriptors[0]);i++) if(equal(name,descriptors[i].name)) {
            if(i>=6 && !extras) return -221;
            Q9X_ModuleInfo info;
            unsigned char *start=descriptors[i].start,*end=descriptors[i].end;
            if(Q9X_ValidateModule(start,end-start,&info)) return -205;
            *out=view(start,end,&info);return 0;
        }
    }
    if((type==15 && equal(name,"pipe")) || (type==13 && equal(name,"pipeman"))) {
        int descriptor=type==15;
        unsigned char *start=descriptor?pipe_module:pipeman_module;
        unsigned char *end=descriptor?pipe_end:pipeman_end;
        Q9X_ModuleInfo info;
        if(Q9X_ValidateModule(start,end-start,&info)) return -205;
        *out=view(start,end,&info);
        if(descriptor) ++pipe_refs; else ++manager_refs;
        return 0;
    }
    if(type==14 && equal(name,"winman")) *out=view(winman_module,winman_end,&wm_info);
    else if(type==15 && equal(name,"ttyx")) *out=view(descriptor_module,descriptor_end,&desc_info);
    else if(type==13 && equal(name,"scf")) {
        ++scf_refs;
        *out=view(scf_module,scf_end,&scf_info);
    } else if(type==14 && equal(name,"scpicns")) {
        ++char_refs;
        *out=view(mux_module,mux_end,&mux_info);
    }
    else if(type==14 && (equal(name,"servicex") || equal(name,"maintpi"))) *out=view(control_module,control_end,&control_info);
    else if(type==14 && (equal(name,"inputx") || equal(name,"usbhost"))) *out=(struct q9a_module_view){fake_images[0],96,88,92};
    else if(type==14 && (equal(name,"outputx") || equal(name,"vidpi"))) *out=(struct q9a_module_view){fake_images[1],96,88,92};
    else if(type==14 && (equal(name,"mirrorx") || equal(name,"usbdev"))) *out=(struct q9a_module_view){fake_images[2],96,88,92};
    else return -221;
    return 0;
}
static void unlink(void *ctx,const struct q9a_module_view *v)
{
    (void)ctx;
    if(v->image==pipe_module) --pipe_refs;
    if(v->image==pipeman_module) --manager_refs;
    if(v->image==scf_module) --scf_refs;
    if(v->image==mux_module) --char_refs;
    for(unsigned n=8;n<=24;n++) if(v->image==instances_data[n]) --links[n];
}
static int instantiate(void *ctx,const struct q9a_module_view *v,uint64_t ceiling,struct q9a_native_allocation *out)
{
    (void)ctx;instances++;
    if(v->image==winman_module) {
        if(!q9a_driver_profile(winman_module,&wm_info) ||
           !q9a_data_initialize(winman_module,&wm_info,wm_data,sizeof(wm_data),(uintptr_t)winman_module,(uintptr_t)wm_data)) return -205;
        out->instance=(struct q9a_driver_instance){wm_data,(q9a_driver_entry)(uintptr_t)(winman_module+wm_info.exec_offset)};
    } else if(v->image==control_module) {
        if(!q9a_driver_profile(control_module,&control_info) ||
           !q9a_data_initialize(control_module,&control_info,control_data,sizeof(control_data),(uintptr_t)control_module,(uintptr_t)control_data)) return -205;
        out->instance=(struct q9a_driver_instance){control_data,(q9a_driver_entry)(uintptr_t)(control_module+control_info.exec_offset)};
    } else {
        unsigned n;for(n=0;n<3 && v->image!=fake_images[n];n++) {}if(n==3) return -205;
        if(n==0) input_ceiling=ceiling;
        out->instance=(struct q9a_driver_instance){(void *)(uintptr_t)(n+1),fake};
    }
    return 0;
}
static unsigned acquisitions;
static int unavailable(void *ctx,const char *name,unsigned type,uint64_t ceiling,struct q9a_driver_instance *out)
{
    (void)ctx;(void)ceiling;(void)out;
    if(type==14 && (equal(name,"outputx") || equal(name,"vidpi"))) acquisitions++;
    return -221;
}
static int quiet(void *ctx,const struct q9a_driver_instance *keep,size_t count)
{ (void)ctx;(void)keep;(void)count;return 0; }
static struct q9a_io_ops io;
static unsigned caller_pid=1;
static int64_t dispatch(unsigned code,uint64_t path,void *buffer,uint64_t count,uint64_t argument)
{
    static unsigned token;
    struct q9a_io_request r={.service=code,.pid=caller_pid,.path=path,.buffer=(uintptr_t)buffer,.count=count,.argument=argument,.token=++token};
    return io.dispatch(io_state,&r);
}
static int report_matches(const char *name,unsigned active,unsigned selector,
                          unsigned paths,unsigned refs,unsigned holds)
{
    struct q9a_module_view descriptor;
    struct q9a_device_info device;
    if(link(0,name+1,15,&descriptor)) return 0;
    int64_t rc=dispatch(Q9A_DEVICE,0,&device,sizeof device,(uintptr_t)&descriptor);
    unlink(0,&descriptor);
    return !rc && equal(name,device.name) && equal(device.driver,"scpicns") &&
           equal(device.manager,"scf") && device.active==active && device.selector==selector &&
           device.paths==paths && device.references==refs && device.attachments==holds;
}
int test(void)
{
    if(Q9X_ValidateModule(descriptor_module,descriptor_end-descriptor_module,&desc_info) ||
       Q9X_ValidateModule(scf_module,scf_end-scf_module,&scf_info) ||
       Q9X_ValidateModule(mux_module,mux_end-mux_module,&mux_info) ||
       Q9X_ValidateModule(control_module,control_end-control_module,&control_info)) return 1;
    /* Invoke the packaged driver directly: it must discover the descriptor's
     * output dependency itself, report failure, and refuse a second start. */
    unsigned char failed_state[Q9A_CHAR_STATE_SIZE] __attribute__((aligned(16)))={0};
    struct q9a_module_view descriptor=view(descriptor_module,descriptor_end,&desc_info);
    struct q9a_device_environment environment={.descriptor=&descriptor,.acquire=unavailable,.quiesce=quiet};
    struct q9a_char_ops chars={0};struct q9a_device_config config={0};
    q9a_char_init start=(q9a_char_init)(uintptr_t)(mux_module+mux_info.exec_offset);
    if(start(failed_state,sizeof(failed_state),&config,&chars,&environment)!=-221 || acquisitions!=1) return 14;
    if(start(failed_state,sizeof(failed_state),&config,&chars,&environment)!=-205 || acquisitions!=1) return 15;
    struct q9a_io_dependencies deps={.allocate=allocate,.release=release,.path_limit=64,
        .link_module=link,.unlink_module=unlink,.create_descriptor=create_descriptor,.instantiate=instantiate,.services={Q9A_DRIVER_ABI,0,0}};
    if(q9a_ioman_start(io_state,sizeof(io_state),&deps,&io) || io.fork(io_state,1,0,"/dd",0)) return 2;
    __asm__ volatile("mov x28,#0x1234":::"memory");
    int64_t path=dispatch(Q9A_I_OPEN,0,"/ttyx",0,3);if(path<0) return 3;
    if(instances!=4 || input_ceiling!=0x40000000 || starts[0]!=1 || starts[1]!=1 || starts[2]!=1) return 4;
    unsigned char c=0;
    /* A pending ReadLn owns the device even across inherited paths. */
    unsigned char pending[16] = {0};
    if(io.fork(io_state,2,1,"/dd",1) ||
       dispatch(Q9A_I_READLN,path,&pending,sizeof pending,0)!=Q9A_IO_AGAIN) return 90;
    if (pending[0]!=0) return 93;
    unsigned prior_reads=reads[0];
    caller_pid=2;
    if(dispatch(Q9A_I_READ,path,&c,1,0)!=Q9A_IO_AGAIN ||
       dispatch(Q9A_I_READLN,path,&pending,sizeof pending,0)!=Q9A_IO_AGAIN ||
       reads[0]!=prior_reads) return 91;
    int64_t other=dispatch(Q9A_I_OPEN,0,"/ttyx",0,3);
    if(other<0 || dispatch(Q9A_I_READ,other,&c,1,0)!=Q9A_IO_AGAIN ||
       reads[0]!=prior_reads || dispatch(Q9A_I_CLOSE,other,0,0,0)) return 94;
    io.cancel(io_state,1);
    if(dispatch(Q9A_I_READLN,path,&pending,sizeof pending,0)!=Q9A_IO_AGAIN ||
       reads[0]==prior_reads) return 92;
    io.cancel(io_state,2);
    /* Stop exactly at the completion boundary, before the next preset. */
    struct q9_scf_preset preset = {.breaks=1U<<9,.length=2,.cursor=1,.text="ac"};
    unsigned char partial_line[255];
    if(dispatch(Q9A_I_SETSTT,path,&preset,sizeof preset,Q9A_SS_PRELOAD)) return 96;
    injected=9;
    if(dispatch(Q9A_I_READLN,path,partial_line,sizeof partial_line,0)!=3 ||
       partial_line[0]!='a' || partial_line[1]!=9 || partial_line[2]!='c') return 97;
    caller_pid=1;
    prior_reads=reads[0];
    if(dispatch(Q9A_I_READ,path,&c,1,0)!=Q9A_IO_AGAIN ||
       dispatch(Q9A_I_SETSTT,path,&preset,sizeof preset,Q9A_SS_PRELOAD)!=-250 ||
       reads[0]!=prior_reads) return 98;
    io.exit(io_state,2);
    caller_pid=1;
    if(writes[1]!=1) return 95;
    writes[1]=0;
    if(dispatch(Q9A_I_READ,path,&c,1,0)!=Q9A_IO_AGAIN || reads[2]) return 6;
    if(dispatch(Q9A_I_WRITE,path,"x",1,0)!=1 || writes[1]!=1 || writes[2]!=0) return 7;
    io.diagnostic(io_state,'d');if(writes[1]!=2 || writes[2]!=0) return 8;
    if(io.control(io_state,3) || statuses!=1 || writes[1]<=2) return 9;
    if(io.control(io_state,2)!=-1) return 10; /* No firmware context in this test. */
    if(dispatch(Q9A_I_CLOSE,path,0,0,0)) return 11;
    path=dispatch(Q9A_I_OPEN,0,"/ttyx",0,3);if(path<0 || instances!=4) return 12;
    uint64_t saved;__asm__ volatile("mov %0,x28":"=r"(saved));if(saved!=0x1234) return 13;
    io.exit(io_state,1);
    if(Q9X_ValidateModule(winman_module,winman_end-winman_module,&wm_info)) return 16;
    if(q9a_ioman_start(io_state,sizeof(io_state),&deps,&io) || io.fork(io_state,1,0,"/dd",0)) return 17;
    const char *paths[]={"/term","/t0","/w2","/w3","/w4","/w1"};
    for(unsigned i=0;i<2;i++) {
        if(dispatch(Q9A_I_OPEN,0,(void *)paths[i],0,3)!=i) return 18+i;
    }
    if(!frames || starts[0]!=2 || starts[1]!=2) return 24;
    if(dispatch(Q9A_I_GETSTT,0,0,0,Q9A_SS_WSIZE)!=((24<<16)|80) ||
       dispatch(Q9A_I_CREATE,0,"/w4",0x333,2)!=2 ||
       dispatch(Q9A_I_CLOSE,2,0,0,0) ||
       dispatch(Q9A_I_GETSTT,0,0,0,Q9A_SS_WSIZE)!=((24<<16)|80)) return 33;
    if(!report_matches("/w4",0,0,0,0,0) || !report_matches("/w",0,1,0,0,0) ||
       !report_matches("/term",1,0,1,1,0) || dispatch(Q9A_DEVICE,0,0,0,0)!=-225) return 80;
    size_t baseline=live;
    unsigned previous_scf=scf_refs, previous_char=char_refs;
    fail_size=Q9A_SCF_STATE_SIZE;
    if(dispatch(Q9A_I_ATTACH,0,"w4",0,0)>=0 || live!=baseline ||
       scf_refs!=previous_scf || char_refs!=previous_char) return 110;
    fail_size=Q9_PIPE_STATE_SIZE;
    if(dispatch(Q9A_I_ATTACH,0,"pipe",0,0)>=0 || live!=baseline ||
       pipe_refs || manager_refs) return 111;
    fail_size=0;
    int64_t prior_pipe=0;
    for(unsigned cycle=0;cycle<2;++cycle) {
        int64_t pipe=dispatch(Q9A_I_ATTACH,0,"pipe",0,0);
        int64_t path=dispatch(Q9A_I_CREATE,0,"/pipe/check",0,3);
        if(pipe<=0 || pipe==prior_pipe || path<0 || pipe_refs!=1 || manager_refs!=1 ||
           dispatch(Q9A_I_DETACH,pipe,0,0,0)!=-250 ||
           dispatch(Q9A_I_CLOSE,path,0,0,0) || dispatch(Q9A_I_DETACH,pipe,0,0,0) ||
           dispatch(Q9A_I_ATTACH,0,"pipe",0,Q9A_ATTACH_LOOKUP)!=-221 ||
           pipe_refs || manager_refs || live!=baseline) return 112;
        prior_pipe=pipe;
    }
    int64_t h=dispatch(Q9A_I_ATTACH,0,"w4",0,0);
    event='F';io.poll(io_state);
    if(dispatch(Q9A_I_READ,0,&c,1,0)!=1 || c!='F') return 60;
    if(!report_matches("/w4",1,0,0,0,1)) return 81;
    if(h<=0 || dispatch(Q9A_I_ATTACH,0,"/w4",0,0)!=h ||
       dispatch(Q9A_I_ATTACH,0,"W4",0,Q9A_ATTACH_ENSURE)!=h ||
       dispatch(Q9A_I_DETACH,h,0,0,0) ||
       dispatch(Q9A_I_ATTACH,0,"w4",0,Q9A_ATTACH_LOOKUP)!=h ||
       dispatch(Q9A_I_OPEN,0,"/w4",0,3)!=2 ||
       dispatch(Q9A_I_DETACH,h,0,0,0) || dispatch(Q9A_I_DETACH,h,0,0,0)!=-221 ||
       dispatch(Q9A_I_WRITE,2,"A",1,0)!=1 || dispatch(Q9A_I_CLOSE,2,0,0,0) ||
       dispatch(Q9A_I_ATTACH,0,"w4",0,Q9A_ATTACH_LOOKUP)!=-221) return 59;
    if(live!=baseline) return 61;
    int64_t next=dispatch(Q9A_I_ATTACH,0,"/w4",0,Q9A_ATTACH_ENSURE);
    if(next<=0 || next==h || dispatch(Q9A_I_DETACH,h,0,0,0)!=-221 ||
       dispatch(Q9A_I_DETACH,next,0,0,0) || live!=baseline) return 62;
    unsigned char line[80];
    for (unsigned i=0;i<80;i++) line[i]='a';
    unsigned start_frames=frames;
    /* The cursor waits on the full line. The next record then touches three lines. */
    if(dispatch(Q9A_I_WRITE,0,line,80,0)!=80 || frames-start_frames!=1) return 35;
    start_frames=frames;
    line[60]=13;
    if(dispatch(Q9A_I_WRITLN,0,line,80,0)!=61 || frames-start_frames!=3) return 36;
    unsigned serial_writes=writes[2];
    if(dispatch(Q9A_I_WRITE,1,line,80,0)!=80 || writes[2]-serial_writes!=80) return 37;
    for(unsigned i=2;i<6;i++)
        if(dispatch(Q9A_I_OPEN,0,(void *)paths[i],0,3)!=i) return 18+i;
    uint32_t group=0;
    if(dispatch(Q9A_I_GETSTT,4,&group,sizeof group,Q9A_SS_GPGROUP) ||
       !group || group>199 || dispatch(Q9A_I_GETSTT,1,&group,sizeof group,Q9A_SS_GPGROUP)!=-208) return 63;
    struct q9a_gp_list gp={0};
    struct q9a_mouse_state mouse;
    unsigned char def[]={27,0x29,0xcc,1,0,96};
    if(dispatch(Q9A_I_WRITE,0,def,sizeof def,0)!=sizeof def ||
       dispatch(Q9A_I_GETSTT,5,&gp,sizeof gp,Q9A_SS_GPLIST) || gp.used!=96 ||
       gp.count!=1 || gp.cursor || gp.slots[0].key!=0xcc01 ||
       dispatch(Q9A_I_GETSTT,0,&gp,sizeof gp-1,Q9A_SS_GPLIST)!=-225 ||
       dispatch(Q9A_I_GETSTT,1,&gp,sizeof gp,Q9A_SS_GPLIST)!=-208 ||
       dispatch(Q9A_I_GETSTT,0,&mouse,sizeof mouse,Q9A_SS_MOUSE) || mouse.connected) return 42;
    uint32_t canvas=~0u;
    unsigned char wide[]={27,0x71,3}, text[]={27,0x71,0};
    if(dispatch(Q9A_I_GETSTT,0,&canvas,sizeof canvas,Q9A_SS_CANVAS_SIZE) || canvas ||
       dispatch(Q9A_I_WRITE,0,wide,sizeof wide,0)!=sizeof wide ||
       dispatch(Q9A_I_GETSTT,0,&canvas,sizeof canvas,Q9A_SS_CANVAS_SIZE) ||
       canvas!=((WM_WIDE_HEIGHT<<16)|WM_WIDE_WIDTH) ||
       dispatch(Q9A_I_GETSTT,0,&mouse,sizeof mouse,Q9A_SS_MOUSE) ||
       dispatch(Q9A_I_WRITE,0,text,sizeof text,0)!=sizeof text) return 87;
    event=WM_GRID;io.poll(io_state);
    if(dispatch(Q9A_I_GETSTT,5,0,0,Q9A_SS_WSIZE)!=((22<<16)|62)) return 25;
    event=WM_FIRST+3;io.poll(io_state);
    event='z';io.poll(io_state);
    if(dispatch(Q9A_I_GETSTT,0,0,0,Q9A_SS_READY)!=-246 ||
       dispatch(Q9A_I_GETSTT,4,0,0,Q9A_SS_READY)!=1 ||
       dispatch(Q9A_I_GETSTT,4,0,0,Q9A_SS_READY)!=1) return 38;
    if(dispatch(Q9A_I_READ,0,&c,1,0)!=Q9A_IO_AGAIN ||
       dispatch(Q9A_I_READ,4,&c,1,0)!=1 || c!='z') return 26;
    if(dispatch(Q9A_I_GETSTT,4,0,0,Q9A_SS_READY)!=-246) return 39;
    if(dispatch(Q9A_I_READ,1,&c,1,0)!=1 || c!='u') return 27;
    writes[2]=0;
    if(dispatch(Q9A_I_WRITE,2,"abc",3,0)!=3 || writes[2]) return 28;
    /* After the /w2 shell exits, stdout-only redirection creates a write path. */
    if(dispatch(Q9A_I_CLOSE,2,0,0,0)) return 29;
    path=dispatch(Q9A_I_CREATE,0,"/w2",0x333,2);
    if(path!=2) return 30;
    struct q9a_path_info record;
    int64_t system=dispatch(Q9A_PATH_REPORT,2,&record,sizeof record,Q9A_PATH_LOCAL);
    if(system<=0 || record.system!=system || record.mode!=2 || record.references!=1 ||
       !equal(record.device,"/w2")) return 83;
    if(dispatch(Q9A_PATH_REPORT,system-1,&record,sizeof record,Q9A_PATH_NEXT)!=system ||
       dispatch(Q9A_PATH_REPORT,system,&record,sizeof record-1,Q9A_PATH_DETAIL)!=-225 ||
       dispatch(Q9A_PATH_REPORT,32,&record,sizeof record,Q9A_PATH_LOCAL)!=-201 ||
       dispatch(Q9A_PATH_REPORT,0,&record,sizeof record,Q9A_PATH_DETAIL)!=-201) return 84;
    unsigned before=frames;
    if(dispatch(Q9A_I_WRITE,path,"mfree",5,0)!=5 || frames!=before+1 || writes[2]) return 31;
    unsigned char gfx[]={27,0x71,2,27,0x72,255,1,2,3,27,0x79,0,0,0,0,1,1,255,27,0x7a};
    if(dispatch(Q9A_I_WRITE,path,gfx,sizeof(gfx),0)!=sizeof(gfx) || raster_color!=0x010203) return 34;
    if(dispatch(Q9A_I_CLOSE,path,0,0,0)) return 32;
    if(dispatch(Q9A_PATH_REPORT,system,&record,sizeof record,Q9A_PATH_DETAIL)!=-201) return 85;
    if(dispatch(Q9A_I_OPEN,0,"/w",0,3)!=2 ||
       dispatch(Q9A_I_OPEN,0,"/w",0,3)!=-221 ||
       dispatch(Q9A_I_DUP,2,0,0,0)!=6 ||
       !report_matches("/w2",1,0,1,2,0) ||
       dispatch(Q9A_PATH_REPORT,system,&record,sizeof record,Q9A_PATH_DETAIL)!=system ||
       record.locals!=((1U<<2)|(1U<<6)) || record.references!=2 || record.pid!=1 ||
       dispatch(Q9A_I_CLOSE,2,0,0,0) ||
       dispatch(Q9A_I_OPEN,0,"/w",0,3)!=-221 ||
       dispatch(Q9A_I_CLOSE,6,0,0,0) ||
       dispatch(Q9A_I_CREATE,0,"/w",0x333,2)!=2) return 43;
    struct q9a_scf_path_options options;
    if(dispatch(Q9A_I_GETSTT,2,&options,sizeof options,Q9A_SS_PATHOPT) || !options.pd_echo) return 45;
    options.pd_echo=0;
    if(dispatch(Q9A_I_SETSTT,2,&options,sizeof options,Q9A_SS_PATHOPT) ||
       dispatch(Q9A_I_OPEN,0,"/w2",0,3)!=6 ||
       dispatch(Q9A_I_GETSTT,6,&options,sizeof options,Q9A_SS_PATHOPT) || !options.pd_echo) return 46;
    unsigned char reset[]={27,0x24,'A'};
    if(dispatch(Q9A_I_WRITE,2,reset,sizeof reset,0)!=sizeof reset ||
       dispatch(Q9A_I_GETSTT,2,0,0,Q9A_SS_WSIZE)!=((22<<16)|62)) return 44;
    if(dispatch(Q9A_I_GETSTT,2,&options,sizeof options,Q9A_SS_PATHOPT) || options.pd_echo ||
       dispatch(Q9A_I_GETSTT,6,0,0,Q9A_SS_WSIZE)!=((22<<16)|62)) return 47;
    /* A process inheriting the three standard paths keeps /w2 in use. */
    if(io.fork(io_state,2,1,"/dd",3)) return 48;
    if(dispatch(Q9A_PATH_REPORT,system,&record,sizeof record,Q9A_PATH_DETAIL)!=system ||
       !record.scf || record.echo || record.pid!=1 || record.references!=2 || record.locals!=4 ||
       dispatch(Q9A_PATH_REPORT,system,&record,sizeof record,(UINT64_C(1)<<32)|Q9A_PATH_DETAIL)!=system ||
       record.pid!=2 || record.locals!=4 ||
       dispatch(Q9A_PATH_REPORT,system,&record,sizeof record,(UINT64_C(2)<<32)|Q9A_PATH_DETAIL)!=0) return 86;
    if(dispatch(Q9A_I_CLOSE,2,0,0,0) ||
       dispatch(Q9A_I_CLOSE,6,0,0,0) || dispatch(Q9A_I_OPEN,0,"/w",0,3)!=-221) return 48;
    io.exit(io_state,2);
    if(dispatch(Q9A_I_OPEN,0,"/w",0,3)!=2 ||
       dispatch(Q9A_I_GETSTT,2,&options,sizeof options,Q9A_SS_PATHOPT) || !options.pd_echo) return 49;
    if(dispatch(Q9A_I_CLOSE,3,0,0,0) || dispatch(Q9A_I_CLOSE,4,0,0,0) ||
       dispatch(Q9A_I_OPEN,0,"/w",0,3)!=3 || dispatch(Q9A_I_OPEN,0,"/w",0,3)!=4) return 50;
    event=WM_FIRST+2;io.poll(io_state);
    event='K';io.poll(io_state);
    if(dispatch(Q9A_I_READ,3,&c,1,0)!=1 || c!='K' ||
       dispatch(Q9A_I_GETSTT,4,0,0,Q9A_SS_READY)!=-246) return 51;
    extras=1;
    if(dispatch(Q9A_I_CREATE,0,"/w8",0x333,2)!=-221 ||
       dispatch(Q9A_I_OPEN,0,"/w20",0,3)!=-221 || links[8]) return 75;
    unsigned char mosaic[]={27,0x70,7};
    if(dispatch(Q9A_I_WRITE,0,mosaic,sizeof mosaic,0)!=sizeof mosaic) return 52;
    for(unsigned fd=6;fd<=25;fd++) {
        if(dispatch(Q9A_I_OPEN,0,"/w",0,3)!=fd) return 53;
        if(dispatch(Q9A_I_WRITE,fd,"hi",2,0)!=2) return 54;
    }
    for(unsigned n=8;n<=24;n++) if(links[n]!=1) return 76;
    if(dispatch(Q9A_I_OPEN,0,"/w8",0,3)!=26 || dispatch(Q9A_I_CLOSE,26,0,0,0) ||
       links[8]!=1 || dispatch(Q9A_I_OPEN,0,"/w",0,3)!=-221) return 55;
    /* A detached descriptor is still registered, with no outstanding links.
       Both named and wildcard attachments must reuse the same module. */
    if(dispatch(Q9A_I_CLOSE,22,0,0,0) || links[21] || !registered[21]) return 78;
    if(!report_matches("/w21",0,0,0,0,0) || links[21]) return 82;
    int64_t held=dispatch(Q9A_I_ATTACH,0,"w",0,0);
    if(held<=0 || dispatch(Q9A_I_ATTACH,0,"w21",0,Q9A_ATTACH_LOOKUP)!=held ||
       dispatch(Q9A_I_DETACH,held,0,0,0) || links[21] ||
       dispatch(Q9A_I_ATTACH,0,"w21",0,Q9A_ATTACH_LOOKUP)!=-221) return 79;
    if(dispatch(Q9A_I_OPEN,0,"/w21",0,3)!=22 || links[21]!=1 ||
       dispatch(Q9A_I_CLOSE,22,0,0,0) || links[21] ||
       dispatch(Q9A_I_OPEN,0,"/w",0,3)!=22 ||
       dispatch(Q9A_I_OPEN,0,"/w",0,3)!=-221 || dispatch(Q9A_I_CLOSE,22,0,0,0) ||
       dispatch(Q9A_I_OPEN,0,"/w",0,3)!=22) return 58;
    unsigned char select[]={27,0x21};
    if(dispatch(Q9A_I_WRITE,21,select,sizeof select,0)!=sizeof select) return 56;
    event='Z';io.poll(io_state);
    if(dispatch(Q9A_I_READ,21,&c,1,0)!=1 || c!='Z') return 57;
    io.exit(io_state,1);
    for(unsigned n=8;n<=24;n++) if(links[n] || !registered[n]) return 77;
    return 0;
}
