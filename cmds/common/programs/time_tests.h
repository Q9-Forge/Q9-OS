/* OS-9000 seconds/tick fields and RTC/software clock separation. */
static int time_snapshot(struct q9a_time *value)
{ return (int)call(Q9A_TIME,(uintptr_t)value,0).value; }
static int time_test(const char *args)
{
    struct q9a_time before,after;
    if (time_snapshot(&before) || call(Q9A_TIME,0,0).value!=-210 ||
        call(Q9A_TIME,(uintptr_t)"read only",0).value!=-210) return 201;
    if (equal(args,"time-unstarted") && (before.seconds || before.ticks || before.usecs)) return 202;
    if (equal(args,"time-no-rtc")) {
        if (before.seconds || before.ticks || call(Q9A_STIME,0,1).value!=-222 ||
            call(Q9A_STIME,123456789,1).value || time_snapshot(&after) || after.seconds!=123456789) return 203;
    } else if (equal(args,"time-unstarted")) {
        if (call(Q9A_STIME,0,1).value || time_snapshot(&after) || !after.seconds || after.ticks>>16!=100) return 204;
    } else {
        if (!before.seconds || before.ticks>>16!=100 || before.usecs!=(before.ticks&65535)*10000) return 205;
        if (call(Q9A_STIME,1709251198,1).value ||
            call4(Q9A_STIME,123456789,2,123456,0).value || time_snapshot(&after) ||
            after.seconds!=123456789 || after.usecs<120000 || after.usecs>=500000) return 206;
        if (call4(Q9A_STIME,0,2,UINT64_MAX,UINT64_MAX).value || time_snapshot(&after) ||
            after.seconds<1709251198 || after.seconds>1709251200) return 207;
        if (call4(Q9A_STIME,1893456000,2,990000,Q9A_SETIME_RTC).value ||
            call(Q9A_STIME,0,1).value || time_snapshot(&after) ||
            after.seconds<1893456000 || after.seconds>1893456001 || after.usecs>500000) return 208;
        if (call4(Q9A_STIME,1709251198,1,UINT64_MAX,UINT64_MAX).value) return 209;
    }
    if (time_snapshot(&before)) return 215;
    if (call(Q9A_STIME,UINT64_MAX,1).value!=-225 || call(Q9A_STIME,1,0).value!=-225 ||
        call4(Q9A_STIME,1,2,1000000,0).value!=-225 || call4(Q9A_STIME,1,2,0,2).value!=-225) return 210;
    if (time_snapshot(&after) || after.seconds<before.seconds || after.seconds>before.seconds+1) return 216;
    if (call(Q9A_STIME,123456789,1).value || time_snapshot(&before)) return 211;
    uint64_t uptime=(uint64_t)call(Q9A_TICKS,0,0).value;
    call(Q9A_SLEEP,116,0);
    if (time_snapshot(&after) || after.seconds<before.seconds+1 || after.seconds>before.seconds+2 ||
        (uint64_t)call(Q9A_TICKS,0,0).value<uptime+115) return 212;
    /* Full unsigned-second range; wall-clock updates leave monotonic waits alone. */
    if (call(Q9A_STIME,UINT32_MAX,1).value || time_snapshot(&after) || after.seconds!=UINT32_MAX ||
        call(Q9A_SLEEP,116,0).value || time_snapshot(&after) || after.seconds>1 ||
        call(Q9A_STIME,1709251198,1).value) return 213;
    put("time services PASS\r\n"); return 0;
}

static int time_set(const char *text)
{
    uint32_t value=0;
    if (!*text) return 214;
    while (*text>='0' && *text<='9') {
        unsigned int digit=(unsigned int)(*text++-'0');
        if (value>UINT32_MAX/10 || (value==UINT32_MAX/10 && digit>UINT32_MAX%10)) return 214;
        value=value*10+digit;
    }
    return *text || call(Q9A_STIME,value,1).value<0 ? 214 : 0;
}
