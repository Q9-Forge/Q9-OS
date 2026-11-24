//-------------------------------------------------------------------------------------------------
// File:         q9x86_initmod.c
//
// Description:  Reader for the Q9 "init" configuration module. The configuration record starts at
//               the module's execution offset; its name fields are offsets from the module start
//               (layout checked with an external init module).
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_initmod.h"
#include "q9x86_errno.h"

#include <stddef.h>

/* Field offsets inside the configuration record (packed, little endian). */
#define IC_INSTALL   0x0CU      /* u32 offset of the installation name */
#define IC_REVISION  0x10U      /* u32 offset of the revision string */
#define IC_SYSGO     0x14U      /* u32 offset of the first module name */
#define IC_SPARAM    0x18U      /* u32 offset of its parameter string */
#define IC_SYSDRIVE  0x1CU      /* u32 offset of the system device name */
#define IC_CONSOLE   0x20U      /* u32 offset of the console name */
#define IC_EXTENS    0x24U      /* u32 offset of the customization list */
#define IC_TICKER    0x28U      /* u32 offset of the ticker name */
#define IC_RTCLOCK   0x2CU      /* u32 offset of the clock module name */
#define IC_IOMAN     0x30U      /* u32 offset of the I/O manager name */
#define IC_PROCS     0x3CU      /* u16 process table entries */
#define IC_PATHS     0x3EU      /* u16 path table entries */
#define IC_EVENTS    0x40U      /* u16 event table entries */
#define IC_TICKSEC   0x42U      /* u16 ticks per second */
#define IC_SLICE     0x44U      /* u16 ticks per time slice */
#define IC_SYSPRI    0x46U      /* u16 initial system priority */
#define IC_MINPTY    0x48U      /* u16 minimum executable priority */
#define IC_MAXAGE    0x4AU      /* u16 maximum natural age */
#define IC_DSPTBL    0x4CU      /* u16 dispatch table entries */
#define IC_CPUCOMPAT 0x4EU      /* u16 system specific flags */
#define IC_COMPAT    0x56U      /* u8  compatibility flags */
#define IC_MAXSIGS   0x58U      /* u16 maximum pending signals */
#define IC_PREIO     0x5AU      /* u32 offset of the pre-I/O module list */
#define IC_SIZE      0x62U      /* bytes of the record that are decoded */

//-------------------------------------------------------------------------------------------------
// Function:     get16
// Description:  Read an unaligned little-endian 16-bit value.
// Parameter:    const uint8_t *p                 process
// Return:       uint16_t                         value
//-------------------------------------------------------------------------------------------------
static uint16_t get16(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

//-------------------------------------------------------------------------------------------------
// Function:     get32
// Description:  Read an unaligned little-endian 32-bit value.
// Parameter:    const uint8_t *p                 process
// Return:       uint32_t                         value
//-------------------------------------------------------------------------------------------------
static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)get16(p) | ((uint32_t)get16(p + 2) << 16);
}

//-------------------------------------------------------------------------------------------------
// Function:     get_string
// Description:  Resolve one name field. Offset 0 means "not set" and gives an empty string; any
//               other offset must point to text that ends inside the module.
// Parameter:    const uint8_t *module            init module image
//               uint32_t size                    module size
//               uint32_t offset                  offset of the text from the module start
//               const char **text                receives the string
// Return:       int                              1 when the field is usable, 0 when it leaves the
//                                                module.
//-------------------------------------------------------------------------------------------------
static int get_string(const uint8_t *module, uint32_t size, uint32_t offset,
                      const char **text)
{
    uint32_t i;

    if (offset == 0U) {
        *text = "";
        return 1;
    }
    for (i = offset; i < size; ++i) {
        if (module[i] == 0U) {
            *text = (const char *)(module + offset);
            return 1;
        }
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_InitParse
// Description:  Decode the configuration record of an init module.
// Parameter:    const uint8_t *module            validated init module
//               const Q9X_ModuleInfo *info       its decoded header
//               Q9X_InitConfig *config           receives the configuration
// Return:       uint32_t                         Q9_ERR_OK, or Q9_ERR_BMID when the record or a
//                                                name field does not lie inside the module.
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_InitParse(const uint8_t *module, const Q9X_ModuleInfo *info,
                       Q9X_InitConfig *config)
{
    const uint8_t *record;
    uint32_t size;

    if (module == NULL || info == NULL || config == NULL)
        return Q9_ERR_PARAM;
    size = info->size;
    if (info->exec_offset < Q9X_MODULE_HEADER_SIZE ||
        info->exec_offset > size || size - info->exec_offset < IC_SIZE)
        return Q9_ERR_BMID;
    record = module + info->exec_offset;

    if (!get_string(module, size, get32(record + IC_INSTALL), &config->install_name) ||
        !get_string(module, size, get32(record + IC_REVISION), &config->revision) ||
        !get_string(module, size, get32(record + IC_SYSGO), &config->sysgo) ||
        !get_string(module, size, get32(record + IC_SPARAM), &config->sysgo_params) ||
        !get_string(module, size, get32(record + IC_SYSDRIVE), &config->system_device) ||
        !get_string(module, size, get32(record + IC_CONSOLE), &config->console) ||
        !get_string(module, size, get32(record + IC_EXTENS), &config->extensions) ||
        !get_string(module, size, get32(record + IC_TICKER), &config->ticker) ||
        !get_string(module, size, get32(record + IC_RTCLOCK), &config->rtclock) ||
        !get_string(module, size, get32(record + IC_IOMAN), &config->ioman) ||
        !get_string(module, size, get32(record + IC_PREIO), &config->preio))
        return Q9_ERR_BMID;

    config->procs = get16(record + IC_PROCS);
    config->paths = get16(record + IC_PATHS);
    config->events = get16(record + IC_EVENTS);
    config->ticks_per_second = get16(record + IC_TICKSEC);
    config->slice = get16(record + IC_SLICE);
    config->system_priority = get16(record + IC_SYSPRI);
    config->min_priority = get16(record + IC_MINPTY);
    config->max_age = get16(record + IC_MAXAGE);
    config->services = get16(record + IC_DSPTBL);
    config->cpu_flags = get16(record + IC_CPUCOMPAT);
    config->compat = record[IC_COMPAT];
    config->max_signals = get16(record + IC_MAXSIGS);
    return Q9_ERR_OK;
}
