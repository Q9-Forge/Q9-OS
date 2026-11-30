/* ARM64 supported profile of the portable OS-9 init_data configuration table. */
#ifndef Q9A_INIT_H
#define Q9A_INIT_H
#include "q9x86_initmod.h"
#include "q9x86_errno.h"
#define Q9A_INIT_RECORD_SIZE 0x76U
static inline uint16_t q9a_init16(const uint8_t *p)
{ return (uint16_t)(p[0] | (uint16_t)p[1] << 8); }
static inline uint32_t q9a_init32(const uint8_t *p)
{ return (uint32_t)q9a_init16(p) | (uint32_t)q9a_init16(p+2) << 16; }
static inline int q9a_init_parse(const uint8_t *m, const Q9X_ModuleInfo *info, Q9X_InitConfig *config)
{
    uint32_t entry=info->exec_offset, end=info->name_offset;
    if (entry<88 || (entry&3) || entry>end || end-entry<Q9A_INIT_RECORD_SIZE) return 0;
    const uint8_t *r=m+entry;
    const uint8_t fields[]={0x0c,0x10,0x14,0x18,0x1c,0x20,0x24,0x28,0x2c,0x30,0x34,0x5a};
    for (unsigned int i=0;i<sizeof(fields);i++) {
        uint32_t offset=q9a_init32(r+fields[i]);
        if (!offset) continue;
        if (offset<entry+Q9A_INIT_RECORD_SIZE || offset>=end) return 0;
        uint32_t n=0, limit=(fields[i]==0x14 || fields[i]==0x28 || fields[i]==0x2c || fields[i]==0x30 || fields[i]==0x34)?31:127;
        while (offset+n<end && m[offset+n]) {
            if (n>=limit || m[offset+n]<32 || m[offset+n]>126) return 0;
            n++;
        }
        if (offset+n==end) return 0;
    }
    /* Unsupported tables and compatibility features must never be silently ignored. */
    if (q9a_init32(r) || q9a_init32(r+0x34) || q9a_init32(r+0x38) || q9a_init32(r+0x5e) ||
        q9a_init16(r+0x50) || r[0x57]) return 0;
    for (unsigned int i=0x62;i<Q9A_INIT_RECORD_SIZE;i++) if(r[i]) return 0;
    if (Q9X_InitParse(m,info,config)!=Q9_ERR_OK) return 0;
    return config->sysgo[0] && config->system_device[0]=='/' && config->console[0]=='/' &&
        config->ticker[0] && config->ioman[0] && !config->extensions[0] && !config->rtclock[0] && !config->preio[0] &&
        config->procs>=1 && config->procs<=16 && config->paths>=3 && config->paths<=64 &&
        !config->events && config->ticks_per_second==100 && config->slice>=1 && config->slice<=100 &&
        config->system_priority==128 && !config->min_priority && !config->max_age && config->services==256 &&
        !config->cpu_flags && config->max_signals>=2 && config->max_signals<=32 && config->compat==8;
}
#endif
