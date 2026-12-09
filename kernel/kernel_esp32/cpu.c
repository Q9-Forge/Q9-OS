/* ESP32 hardware implementations for the existing Q9 kernel interfaces. */
#include "q9x86_port.h"
#include "q9x86_console.h"
#include "q9x86_fmt.h"
#include "q9x86_sysglob.h"
#include "q9x86_errno.h"
#include "q9x86_task.h"
#include "q9x86_osproc.h"
uint32_t q9e_mode, q9e_kernel_stack;
void Q9X_GdtInit(void) {}
void Q9X_GdtSetSysGlobals(uint32_t address)
{ __asm__ volatile("wur %0, threadptr" :: "a"(address)); }
void Q9X_TssSetKernelStack(uint32_t address) { q9e_kernel_stack=address; }
void Q9E_TrapInit(void)
{ extern char q9e_vectors[];__asm__ volatile("wsr %0, vecbase; rsync" :: "a"(q9e_vectors)); }
/* No x86 I/O port bus exists on ESP32. Never pretend to perform port I/O. */
void Q9X_Out8(uint16_t port,uint8_t value) { (void)port;(void)value;Q9X_Panic("x86 port I/O",0); }
uint8_t Q9X_In8(uint16_t port) { (void)port;Q9X_Panic("x86 port I/O",0);return 0; }
uint32_t Q9X_NativeModuleEntry(uint32_t entry,void *statics,void *globals)
{ return ((uint32_t(*)(void *,void *))Q9E_CodeAddress(entry))(statics,globals); }
uint32_t Q9X_NativeService(uint32_t routine,uint32_t data,uint8_t *block,void *process,void *frame)
{ return ((uint32_t(*)(uint32_t,void *,void *,void *))Q9E_CodeAddress(routine))(data,block,process,frame); }
uint32_t Q9X_NativeIrq(uint32_t entry,uint32_t statics,uint32_t eax,void *frame,uint32_t vector)
{ return ((uint32_t(*)(uint32_t,uint32_t,void *,uint32_t))Q9E_CodeAddress(entry))(statics,eax,frame,vector); }
void Q9X_NativeTrap(uint32_t entry,uint32_t statics,void *frame,uint32_t words)
{ ((void(*)(uint32_t,void *,uint32_t))Q9E_CodeAddress(entry))(statics,frame,words); }
void Q9X_NativeTrapSetup(uint32_t entry,uint32_t statics,uint32_t trap,uint32_t first,uint32_t second)
{ ((void(*)(uint32_t,uint32_t,uint32_t,uint32_t))Q9E_CodeAddress(entry))(statics,trap,first,second); }
uint32_t Q9E_SystemCall(uint8_t *block) { return Q9X_SvcFromSystem(block); }
Q9X_TrapFrame *Q9E_Dispatch(Q9X_TrapFrame *frame)
{
    uint32_t cause;__asm__ volatile("rsr %0, exccause":"=a"(cause));
    if(cause==4) frame->vector=Q9X_VEC_IRQ_BASE;
    else if(cause==1) { frame->vector=frame->ebx;frame->eip+=3; }
    else {
        Q9X_TrapErrorCode=cause;
        /* Present the common Xtensa faults through their closest Q9/x86
         * exception vectors; preserve the raw EXCCAUSE as the error code. */
        switch(cause) {
        case 0: frame->vector=6; break;       /* illegal instruction */
        case 5: frame->vector=12; break;      /* alloca/stack overflow */
        case 6: frame->vector=0; break;       /* integer divide by zero */
        case 18: frame->vector=7; break;      /* coprocessor disabled */
        case 2: case 3: case 9: case 10: case 11: case 12:
        case 14: case 15: case 16: case 17: case 20: case 21:
            frame->vector=14; break;          /* instruction/data access */
        default: frame->vector=13; break;     /* general protection */
        }
    }
    return Q9X_IsrDispatch(frame);
}

void Q9E_FilterServices(void)
{
    extern void Q9E_FlashInstall(void);
    Q9E_FlashInstall();
    /* These services contain x86 instruction/register conventions. Do not
     * advertise them until their Xtensa implementations are available. */
    const unsigned unsupported[]={Q9_SVC_DFORK,Q9_SVC_DFORKM,Q9_SVC_DEXEC,
        Q9_SVC_DEXIT,Q9_SVC_DATTACH,Q9_SVC_THCREATE,Q9_SVC_THEXIT,Q9_SVC_THCTL,
        Q9_SVC_TLINK,Q9_SVC_TLINKM,Q9_SVC_SLINK,Q9_SVC_SLINKM};
    for(unsigned i=0;i<sizeof(unsupported)/sizeof(*unsupported);i++)
        (void)Q9X_SvcSet(&Q9X_g.svc,Q9X_SVC_USER|Q9X_SVC_SYSTEM,unsupported[i],0,0,0,1,2);
}

uint32_t Q9E_BindKernel(void)
{
    Q9X_ModDirEntry *entry=0;
    uint32_t error=Q9X_ModDirLink(&Q9X_g.moddir,"kernel",Q9X_MT_ANY,&entry);
    if(error)return error;
    if((uintptr_t)entry->module!=0x3f410000U)return Q9_ERR_BMID;
    Q9X_Process *system=Q9X_g.sched.idle;
    system->module_entry=entry;
    system->name=Q9X_ModDirName(entry);
    Q9X_PbPut32(system->os_data,Q9X_PDA_MODULE,(uintptr_t)entry->module);
    return Q9_ERR_OK;
}

int Q9X_NativeModuleAddressValid(const uint8_t *module,uint32_t entry_address)
{
    uintptr_t address=(uintptr_t)module;
    return address >= 0x3f400000U && address < 0x3f7f0000U &&
           entry_address == (uint32_t)address;
}
