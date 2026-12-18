#include "../../core/boot_output.h"
#include "memory.h"
/* Boot test for the ARM task and service calling conventions. */
#include "q9_port.h"
#include "q9k_sysglob.h"
#include "q9k_syscall.h"
#include "q9k_svcnum.h"
#include "q9k_task.h"

extern int zero_system_boot;
static volatile uint32_t received;
static uint32_t worker(void *argument)
{
    uint8_t pb[Q9X_PB_MAXSIZE] = {0};
    Q9X_PbPut16(pb, Q9X_PB_CODE, Q9_SVC_TIME);
    Q9X_PbPut16(pb, Q9X_PB_EDITION, Q9X_SVC_EDITION);
    Q9X_PbPut32(pb, Q9X_PB_PARAMSIZE, sizeof(pb));
    Q9X_PbPut32(pb, Q9X_PB_ERROR, 0xffffffffU);
    register uint8_t *request __asm__("r0") = pb;
    __asm__ volatile("svc #0x80" : "+r"(request)::"memory", "cc");
    uint32_t rate = Q9X_PbGet32(pb, Q9X_TIME_TICKS) >> 16;
    if (Q9X_PbGet32(pb, Q9X_PB_ERROR) || !rate || rate != Q9X_g.init.ticks_per_second) return 1;
    if (!zero_system_boot || Q9_BOOT_DEBUG) Q9X_KPrintf("ARM32 Q$Time %u Hz\n", rate);
    received = (uintptr_t)argument;
    return 0;
}
int Q9X_SelfTest(void)
{
    size_t before = Q9X_g.arena.free_size;
    uint32_t start = Q9X_g.sched.ticks;
    if (Q9X_TaskCreateKernel(worker, (void *)0x51390042, 128, 4096, "arm-test", 0)) return 1;
    while ((!received || Q9X_g.sched.ticks - start < 3) && Q9X_g.sched.ticks - start < 100)
        Q9X_IrqWait();
    Q9X_IrqDisable();
    Q9X_TaskReap();
    if (!zero_system_boot || Q9_BOOT_DEBUG) Q9X_KPrintf("ARM32 ticks %u switches %u argument %08x\n", Q9X_g.sched.ticks, Q9X_g.switches,
                received);
    if (received != 0x51390042 || before != Q9X_g.arena.free_size || Q9X_g.switches < 2) return 1;
    extern void zero_test_passed(void) __attribute__((noreturn));
    if (zero_system_boot) {
        extern void zero_system_console(void);
        if (Q9X_g.init.ioman[0]) zero_system_console();
        return 0;
    }
    zero_test_passed();
}

#include "module_format.h"
#include "q9k_string.h"

/* Link by name through the common boot directory. Run the same text with
 * two private areas, then run a copy at a different address. */
int zero_pic_test(void)
{
    Q9X_ModDirEntry *e;
    if (Q9X_ModDirLink(&Q9X_g.moddir, "picprobe", Q9X_MT_SYSTEM, &e)) return 1;
    size_t before = Q9X_g.arena.free_size;
    size_t stride = (e->info.data_size + 7U) & ~7U;
    size_t bytes = 3 * stride + e->info.size;
    void *block = NULL;
    int failed = 1;
    if (!q9a_module_integrity(e->module, e->info.size) || stride > 4096 ||
        Q9X_ArenaAlloc(&Q9X_g.arena, &bytes, &block))
        goto done;
    uint8_t *data = block;
    uint8_t *copy = data + 3 * stride;
    memcpy(copy, e->module, e->info.size);
    zero_publish_code();
    for (unsigned i = 0; i < 3; i++) {
        const uint8_t *text = i == 2 ? copy : e->module;
        uint8_t *base = data + i * stride;
        memset(base, 0xa5, stride);
        if (Q9X_ApplyRelocations(text, e->info.size, base, e->info.data_size, (uintptr_t)text,
                                 (uintptr_t)base))
            goto done;
    }
    for (unsigned round = 1; round <= 2; round++) {
        for (unsigned i = 0; i < 3; i++) {
            const uint8_t *text = i == 2 ? copy : e->module;
            uint32_t pc = Q9X_ModuleEntry(text, (uintptr_t)text);
            if (Q9X_NativeModuleEntry(pc, data + i * stride, Q9X_g.os_globals) !=
                0x51390000U + round)
                goto done;
        }
    }
    if (memcmp(copy, e->module, e->info.size) || !q9a_module_integrity(copy, e->info.size))
        goto done;
    Q9X_KPrintf("picprobe code %08x %08x, 3 private areas of %u bytes\n", (uintptr_t)e->module,
                (uintptr_t)copy, e->info.data_size);
    failed = 0;
done:
    if (block) Q9X_ArenaFree(&Q9X_g.arena, block, bytes);
    return Q9X_ModDirUnlink(&Q9X_g.moddir, e) || failed || before != Q9X_g.arena.free_size;
}
