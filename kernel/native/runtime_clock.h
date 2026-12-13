/* RTC attachment and wall-clock services. Included by runtime.c. */
static int attach_rtc(void)
{
    if (rtc.abi==Q9A_RTC_ABI) return 0;
    if (!init_config.rtclock[0]) return -(int)Q9_ERR_NOCLK;
    Q9X_ModDirEntry *module;
    if (Q9X_ModDirFind(&directory,init_config.rtclock,Q9X_MT_SYSTEM,&module)!=Q9_ERR_OK) return -(int)Q9_ERR_MNF;
    if (!module->info.exec_offset) return -(int)Q9_ERR_NEMOD;
    publish_code((uint8_t *)(uintptr_t)module->module,module->info.size);
    q9a_rtc_init init=(q9a_rtc_init)(uintptr_t)(module->module+module->info.exec_offset);
    if (init(&rtc) || rtc.abi!=Q9A_RTC_ABI ||
        !ticker_function((uintptr_t)rtc.read,module) || !ticker_function((uintptr_t)rtc.write,module)) {
        memset(&rtc,0,sizeof(rtc)); return -(int)Q9_ERR_NEMOD;
    }
    if (Q9X_ModDirLinkEntry(&directory,module)!=Q9_ERR_OK) { memset(&rtc,0,sizeof(rtc)); return -(int)Q9_ERR_MNF; }
    return 0;
}
static int set_wall(uint64_t seconds, uint64_t edition, uint64_t usecs, uint64_t flags)
{
    if (seconds>UINT32_MAX || (edition!=1 && edition!=2) ||
        (edition==2 && seconds && (usecs>=1000000 || flags&~(uint64_t)Q9A_SETIME_RTC))) return -(int)Q9_ERR_PARAM;
    int hardware=!seconds || edition==1 || (flags&Q9A_SETIME_RTC);
    if (hardware) {
        int error=attach_rtc();
        if (error && (!seconds || error!=-(int)Q9_ERR_NOCLK)) return error;
    }
    if (!seconds) { seconds=rtc.read(); usecs=0; }
    else {
        if (hardware && rtc.abi==Q9A_RTC_ABI) rtc.write((uint32_t)seconds);
        if (edition==1) usecs=0;
    }
    wall_base_us=seconds*UINT64_C(1000000)+(usecs/10000)*10000;
    wall_tick=ticks(); wall_running=1;
    return 0;
}
static struct q9a_time get_wall(void)
{
    if (!wall_running) return (struct q9a_time){0,0,0};
    uint64_t usecs=wall_base_us+(ticks()-wall_tick)*10000;
    uint32_t fraction=(uint32_t)(usecs%1000000);
    return (struct q9a_time){(uint32_t)(usecs/1000000),100U<<16|fraction/10000,fraction};
}
