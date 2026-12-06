/*-------------------------------------------------------------------------------------------------
 * File:         q9k_initmod.c
 *
 * Description:  Reader for the little-endian Q9-System "init" configuration module (see
 *               q9k_initmod.h). The configuration record starts at the module's execution
 *               offset; its name fields are offsets from the module start.
 * Owner:        afoe / gud
 * Version:      0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version                                                          | gud
 *---------+-----+--------------------------------------------------------------------------+------
 */

#include "q9k_initmod.h"
#include "q9k_endian.h"
#include "q9k_errno.h"

#ifndef Q9K_INITMOD_C
#define Q9K_INITMOD_C

/* Field offsets inside the configuration record (packed, little endian). */
#define Q9K_IC_INSTALL   0x0CU  /* u32 offset of the installation name */
#define Q9K_IC_REVISION  0x10U  /* u32 offset of the revision string */
#define Q9K_IC_SYSGO     0x14U  /* u32 offset of the first module name */
#define Q9K_IC_SPARAM    0x18U  /* u32 offset of its parameter string */
#define Q9K_IC_SYSDRIVE  0x1CU  /* u32 offset of the system device name */
#define Q9K_IC_CONSOLE   0x20U  /* u32 offset of the console name */
#define Q9K_IC_EXTENS    0x24U  /* u32 offset of the customization list */
#define Q9K_IC_TICKER    0x28U  /* u32 offset of the ticker name */
#define Q9K_IC_RTCLOCK   0x2CU  /* u32 offset of the clock module name */
#define Q9K_IC_IOMAN     0x30U  /* u32 offset of the I/O manager name */
#define Q9K_IC_PROCS     0x3CU  /* u16 process table entries */
#define Q9K_IC_PATHS     0x3EU  /* u16 path table entries */
#define Q9K_IC_EVENTS    0x40U  /* u16 event table entries */
#define Q9K_IC_TICKSEC   0x42U  /* u16 ticks per second */
#define Q9K_IC_SLICE     0x44U  /* u16 ticks per time slice */
#define Q9K_IC_SYSPRI    0x46U  /* u16 initial system priority */
#define Q9K_IC_MINPTY    0x48U  /* u16 minimum executable priority */
#define Q9K_IC_MAXAGE    0x4AU  /* u16 maximum natural age */
#define Q9K_IC_DSPTBL    0x4CU  /* u16 dispatch table entries */
#define Q9K_IC_CPUCOMPAT 0x4EU  /* u16 system specific flags */
#define Q9K_IC_COMPAT    0x56U  /* u8  compatibility flags */
#define Q9K_IC_MAXSIGS   0x58U  /* u16 maximum pending signals */
#define Q9K_IC_PREIO     0x5AU  /* u32 offset of the pre-I/O module list */
#define Q9K_IC_SIZE      0x62U  /* bytes of the record that are decoded */

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_initmod_get_string
 * Description:  Resolves one name field inside the init module. Offset 0 means "not set" and
 *               yields an empty string; any other offset must point to a NUL-terminated string
 *               inside [0, size).
 * Parameter:    const uint8_t *module            init module image
 *               uint32_t size                    module size in bytes
 *               uint32_t offset                  offset from module start
 *               const char **text                receives the string pointer
 * Return:       int                              Q9K_TRUE if valid, else Q9K_FALSE
 *-------------------------------------------------------------------------------------------------
 */
Q9K_PRIVATE int q9k_initmod_get_string(const uint8_t *module,
                                       uint32_t size,
                                       uint32_t offset,
                                       const char **text)
{
    uint32_t i;

    if (offset == 0U) {
        *text = "";
        return Q9K_TRUE;
    }
    for (i = offset; i < size; ++i) {
        if (module[i] == 0U) {
            *text = (const char *)(module + offset);
            return Q9K_TRUE;
        }
    }
    return Q9K_FALSE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:     q9k_initmod_parse
 * Description:  Decodes the configuration record of a validated init module.
 * Parameter:    const uint8_t *module            validated init module
 *               const Q9K_ModuleInfo *info       its decoded header
 *               Q9K_InitConfig *config           receives the decoded configuration
 * Return:       uint32_t                         Q9K_ERR_OK, Q9K_ERR_PARAM or Q9K_ERR_BMID
 *-------------------------------------------------------------------------------------------------
 */
Q9K_API uint32_t q9k_initmod_parse(const uint8_t *module,
                                   const Q9K_ModuleInfo *info,
                                   Q9K_InitConfig *config)
{
    const uint8_t *record;
    uint32_t size;

    if (module == NULL || info == NULL || config == NULL)
        return Q9K_ERR_PARAM;
    size = info->size;
    if (info->exec_offset < Q9K_MODULE_HEADER_SIZE ||
        info->exec_offset > size || size - info->exec_offset < Q9K_IC_SIZE)
        return Q9K_ERR_BMID;
    record = module + info->exec_offset;

    if (!q9k_initmod_get_string(module, size, q9k_read_u32_le(record + Q9K_IC_INSTALL),
                                &config->install_name) ||
        !q9k_initmod_get_string(module, size, q9k_read_u32_le(record + Q9K_IC_REVISION),
                                &config->revision) ||
        !q9k_initmod_get_string(module, size, q9k_read_u32_le(record + Q9K_IC_SYSGO),
                                &config->sysgo) ||
        !q9k_initmod_get_string(module, size, q9k_read_u32_le(record + Q9K_IC_SPARAM),
                                &config->sysgo_params) ||
        !q9k_initmod_get_string(module, size, q9k_read_u32_le(record + Q9K_IC_SYSDRIVE),
                                &config->system_device) ||
        !q9k_initmod_get_string(module, size, q9k_read_u32_le(record + Q9K_IC_CONSOLE),
                                &config->console) ||
        !q9k_initmod_get_string(module, size, q9k_read_u32_le(record + Q9K_IC_EXTENS),
                                &config->extensions) ||
        !q9k_initmod_get_string(module, size, q9k_read_u32_le(record + Q9K_IC_TICKER),
                                &config->ticker) ||
        !q9k_initmod_get_string(module, size, q9k_read_u32_le(record + Q9K_IC_RTCLOCK),
                                &config->rtclock) ||
        !q9k_initmod_get_string(module, size, q9k_read_u32_le(record + Q9K_IC_IOMAN),
                                &config->ioman) ||
        !q9k_initmod_get_string(module, size, q9k_read_u32_le(record + Q9K_IC_PREIO),
                                &config->preio))
        return Q9K_ERR_BMID;

    config->procs = q9k_read_u16_le(record + Q9K_IC_PROCS);
    config->paths = q9k_read_u16_le(record + Q9K_IC_PATHS);
    config->events = q9k_read_u16_le(record + Q9K_IC_EVENTS);
    config->ticks_per_second = q9k_read_u16_le(record + Q9K_IC_TICKSEC);
    config->slice = q9k_read_u16_le(record + Q9K_IC_SLICE);
    config->system_priority = q9k_read_u16_le(record + Q9K_IC_SYSPRI);
    config->min_priority = q9k_read_u16_le(record + Q9K_IC_MINPTY);
    config->max_age = q9k_read_u16_le(record + Q9K_IC_MAXAGE);
    config->services = q9k_read_u16_le(record + Q9K_IC_DSPTBL);
    config->cpu_flags = q9k_read_u16_le(record + Q9K_IC_CPUCOMPAT);
    config->compat = record[Q9K_IC_COMPAT];
    config->max_signals = q9k_read_u16_le(record + Q9K_IC_MAXSIGS);
    return Q9K_ERR_OK;
}

#endif /* Q9K_INITMOD_C */
