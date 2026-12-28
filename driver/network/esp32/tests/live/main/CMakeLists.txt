set(drv "${CMAKE_CURRENT_LIST_DIR}/../../..")
set(root "${drv}/../../..")
set(net "${root}/manager/network/common")
if(DEFINED ENV{Q9_LOADER})
    if(Q9_EMULATOR)
        add_compile_definitions(Q9_EMULATOR=1)
    endif()
    idf_component_register(SRCS "${drv}/worker.c" "${drv}/esp_start.c" "${drv}/esp_idf.c"
        "${drv}/station.c" "${net}/service.c" "${net}/tcp.c" "${net}/route.c"
        "${net}/module.c" "${net}/dns.c"
        EMBED_FILES "$ENV{Q9_LOADER}" INCLUDE_DIRS "${drv}" "${root}/include" "${net}" "${root}/kernel/core"
        PRIV_REQUIRES esp_wifi esp_event esp_timer spi_flash wpa_supplicant)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE Q9_TCP_SLOTS=1 Q9_UDP_SLOTS=1 Q9_TCP_LINGER=32 Q9_DNS_CACHE=2 Q9_ENTRY=$ENV{Q9_ENTRY})
    return()
endif()
idf_component_register(SRCS "live.c" "${drv}/esp_start.c" "${drv}/esp_idf.c"
    "${drv}/station.c" "${net}/service.c" "${net}/tcp.c" "${net}/route.c"
    INCLUDE_DIRS "${drv}" "${net}" "${root}/include"
    PRIV_REQUIRES esp_wifi esp_event esp_timer)
