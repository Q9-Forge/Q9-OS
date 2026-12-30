#include "probe.h"
#ifdef Q9A_WIFI_PROBE
#include "trial.h"
#include "q9wifi_profile.h"
#include "q9wifi_files.h"
#include "q9wifi_scan.h"
extern int pi400_trial(struct pi400_station *,const struct q9a_driver_services *,const struct radio_trial *);
#endif
static struct q9a_driver_services services;
static struct pi400_station station;

int64_t q9a_driver_dispatch(void *state,uint64_t op,uintptr_t a,uintptr_t n)
{
    (void)state;
    if(op==Q9D_START && a && (!n || n==sizeof services)) {
        station.ready=0;
        services=*(const struct q9a_driver_services *)a;
        return services.abi==Q9A_DRIVER_ABI?0:-1;
    }
    if(op==Q9D_CONNECTED) return station.ready && station.boot.link && station.boot.keyed;
    if(op==Q9D_MILLIS && station.ready) return station.host.io.millis(station.host.io.context);
    if(op==Q9D_PROBE && station.boot.keyed && station.ready) return -250;
#ifdef Q9A_WIFI_PROBE
    if(op==Q9D_CONTROL && !a && !n) {
        pi400_cancel_join(&station,&services);
        return 0;
    }
    if(op==Q9D_RECONNECT) return pi400_reconnect(&station,&services,a!=0);
    if(op==Q9D_WRITE_RECORD && a && n==sizeof(struct q9_wifi_chunk))
        return pi400_stage(&station,&services,(void *)a);
    if(op==Q9D_CONTROL && a && n==sizeof(struct q9_wifi_scan)) return pi400_survey(&station);
    if(op==Q9D_STATUS && a && n==sizeof(struct q9_wifi_scan)) return pi400_survey_page(&station,(void *)a);
    if(op==Q9D_CONTROL && a && n==Q9_PROFILE_SIZE)
        return pi400_profile(&station,&services,(void *)a,0);
    if(op==Q9D_STATUS && a && n==Q9_PROFILE_SIZE)
        return pi400_profile(&station,&services,(void *)a,1);
    if(op==Q9D_PROBE && a && n==sizeof(struct radio_trial))
        return pi400_trial(&station,&services,(void *)a);
#endif
    if(op==Q9D_PROBE && (!a || n==sizeof(struct q9_firmware_source)))
        return q9_pi400_wifi_probe(&services,&station,(const struct q9_firmware_source *)a,0);
    if(op==Q9D_STOP) {
        if(station.ready && q9_pi400_radio_off(&services)) return -1;
        q9_clear_private(&station,sizeof station);
        services=(struct q9a_driver_services){0};return 0;
    }
    if(station.ready) {
        if(op==Q9D_CONTROL && a && n==sizeof(struct q9_wifi_join))
            return brcm_join(&station.boot,(void *)a);
        return brcm_station_io(&station.boot,op,a,n);
    }
    return -1;
}
