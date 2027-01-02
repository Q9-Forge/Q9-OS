/* Init configuration, boot-directory validation and initial process startup. */
#include "boot_timing.h"
/* Portable OS-9 init_data, located through the module's m_exec field. */
static void read_init(void)
{
    Q9X_ModDirEntry *module;
    if (Q9X_ModDirFind(&directory, "init", Q9X_MT_SYSTEM, &module) != Q9_ERR_OK) {
        q9a_puts("Q9 " Q9A_RUNTIME_ARCH ": required init module not found\r\n"); q9a_kernel_fault();
    }
    if (!q9a_init_parse(module->module, &module->info, &init_config) ||
        Q9X_ModDirLinkEntry(&directory, module) != Q9_ERR_OK) {
        q9a_puts("Q9 " Q9A_RUNTIME_ARCH ": invalid init configuration\r\n"); q9a_kernel_fault();
    }

}

void q9a_start_runtime(Q9X_Arena *memory, uint64_t started, uint64_t frequency,
                       const struct q9a_boot_info *boot_info)
{
    arena = memory; boot_counter = started; counter_frequency = frequency;
    /* Directory growth updates these pointers. Keep them in zero-fill state,
       outside the kernel module bytes read by ident and save. */
    modules = initial_modules;
    module_state = initial_module_state;
    Q9X_ModDirInit(&directory, modules, INITIAL_MODULE_SLOTS);
    Q9X_ModDirEntry *kernel;
    uint32_t kernel_size = q9a_read32(q9a_kernel_module + 4);
    if (kernel_size < 88 || !q9a_module_integrity(q9a_kernel_module, kernel_size)) {
        q9a_puts("Q9 kernel: invalid kernel module image\r\n"); q9a_kernel_fault();
    }
    uint32_t insert_error=Q9X_ModDirInsert(&directory, q9a_kernel_module, kernel_size, &kernel);
    if (insert_error != Q9_ERR_OK) {
        q9a_puts("Q9 kernel: cannot register kernel module (");
        q9a_early_putchar("0123456789ABCDEF"[(insert_error>>4)&15]);
        q9a_early_putchar("0123456789ABCDEF"[insert_error&15]);
        q9a_puts(")\r\n"); q9a_kernel_fault();
    }
    if (kernel->info.type != Q9X_MT_SYSTEM ||
        Q9X_ModDirLinkEntry(&directory, kernel) != Q9_ERR_OK) {
        q9a_puts("Q9 kernel: invalid kernel module type or link\r\n"); q9a_kernel_fault();
    }
    const struct q9a_boot_environment *env=q9a_environment();
    if (!inside((uintptr_t)boot_info, sizeof(*boot_info), env->loader_start, env->module_start+env->module_size-env->loader_start) ||
        boot_info->magic != Q9A_BOOT_MAGIC || boot_info->count > (env->module_start+env->module_size-env->loader_start)/sizeof(*boot_info->modules) ||
        !inside((uintptr_t)boot_info->modules, boot_info->count * sizeof(*boot_info->modules),
                env->loader_start, env->module_start+env->module_size-env->loader_start)) q9a_kernel_fault();
    if(reserve_module_slots((uint32_t)boot_info->count)) q9a_kernel_fault();
    for (uint64_t i = 0; i < boot_info->count; i++) {
        const uint8_t *m = boot_info->modules[i].start;
        uintptr_t end = (uintptr_t)boot_info->modules[i].end;
        size_t size = end >= (uintptr_t)m ? end - (uintptr_t)m : 0;
        if (!inside((uintptr_t)m, size, env->loader_start, env->module_start+env->module_size-env->loader_start)) q9a_kernel_fault();
        Q9X_ModuleInfo info;
        if (size < 88 || size > UINT32_MAX || ((uintptr_t)m & 4095) ||
            boot_info->modules[i].abi != Q9A_ABI_REV ||
            !q9a_module_integrity(m, size) ||
            Q9X_ValidateModule(m, (uint32_t)size, &info) != Q9X_MODULE_OK ||
            info.size != size || (info.type != Q9X_MT_PROGRAM && info.type != Q9X_MT_SYSTEM && info.type != Q9X_MT_FILEMAN && info.type != Q9X_MT_DRIVER && info.type != Q9X_MT_DESCRIPTOR) || info.language != 1 ||
            (info.exec_offset && (info.exec_offset < 88 || (info.exec_offset & 3) || info.exec_offset >= info.name_offset)) ||
            ((info.type == Q9X_MT_PROGRAM || info.type == Q9X_MT_FILEMAN || info.type == Q9X_MT_DRIVER || info.type == Q9X_MT_DESCRIPTOR) && !info.exec_offset) ||
            info.data_size > Q9A_MAX_MODULE_DATA ||
            (info.type==Q9X_MT_PROGRAM ? (!q9a_data_valid(m,&info) || !q9a_program_profile(m,info.exec_offset,info.idata_offset)) : (Q9X_ModuleRequiresRelocation(&info) && !q9a_driver_profile(m,&info))) ||
            (info.type == Q9X_MT_PROGRAM && (info.stack_size < 4096 || info.stack_size > 65536)) ||
            (info.type != Q9X_MT_PROGRAM && ((!q9a_driver_profile(m,&info) && info.data_size) || info.stack_size ||
                (info.type != Q9X_MT_DESCRIPTOR && !(info.attributes & Q9X_MA_SUPSTAT)))) ||
            Q9X_ModDirInsert(&directory, m, (uint32_t)size, 0) != Q9_ERR_OK) {
            q9a_puts("Q9 "); q9a_puts(Q9A_RUNTIME_ARCH); q9a_puts(": invalid boot module ");
            q9a_early_putchar((char)('0'+(i%10)));
            q9a_puts("\r\n"); q9a_kernel_fault();
        }
    }
    boot_mark(q9a_puts,"modules registered",frequency);
    Q9X_ModDirEntry *platform_module;
    if(Q9X_ModDirFind(&directory,"platform",Q9X_MT_SYSTEM,&platform_module)!=Q9_ERR_OK ||
       !platform_module->info.exec_offset || Q9X_ModDirLinkEntry(&directory,platform_module)!=Q9_ERR_OK) {
        q9a_puts("Q9 " Q9A_RUNTIME_ARCH ": required platform module not found\r\n");q9a_kernel_fault();
    }
    publish_code((uint8_t *)(uintptr_t)platform_module->module,platform_module->info.size);
    struct q9a_platform_ops ops={0};
    q9a_platform_init initialize=(q9a_platform_init)(uintptr_t)(platform_module->module+platform_module->info.exec_offset);
    if(initialize(&ops) || ops.abi!=Q9A_PLATFORM_ABI ||
       !ticker_function((uintptr_t)ops.idle,platform_module) ||
       !ticker_function((uintptr_t)ops.power,platform_module) ||
       (ops.firmware_call && !ticker_function((uintptr_t)ops.firmware_call,platform_module))) q9a_kernel_fault();
    q9a_platform_set(&ops);
    q9k64_set_exception_vector((uintptr_t)q9a_vectors);
    read_init();
    struct q9a_fork_request initial={.param_size=(uint32_t)strlen(init_config.sysgo_params)};
    if (spawn(init_config.sysgo, init_config.sysgo_params, &initial, 0) < 0) {
        q9a_puts("Q9 " Q9A_RUNTIME_ARCH ": cannot start init program\r\n"); q9a_kernel_fault();
    }
    boot_mark(q9a_puts,"initial process",frequency);
    start_ticker();
    if (!(init_config.compat&4)) {
        int error=set_wall(0,1,0,0);
        if (error && error!=-(int)Q9_ERR_NOCLK) {
            q9a_puts("Q9 " Q9A_RUNTIME_ARCH ": cannot initialize real-time clock\r\n"); q9a_kernel_fault();
        }
    }
    q9a_enter_user(schedule());
}
