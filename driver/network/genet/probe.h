#pragma once
#include <stdint.h>
/* Broadcom GENET v5. Linux v6.12 bcmgenet.h, bcmgenet.c and
 * arch/arm/boot/dts/broadcom/bcm2711.dtsi document the register layout.
 * No PHY writes, MAC reset or DMA during discovery. */
struct genet_bus {
    void *context;
    uint32_t (*read)(void *,unsigned);
    void (*write)(void *,unsigned,uint32_t);
    uint32_t (*millis)(void *);
};
struct genet_phy {
    uint32_t id;
    uint8_t address,linked,autoneg_complete;
};
enum { GENET_UNKNOWN=-1, GENET_BUSY=-2, GENET_NO_PHY=-3, GENET_READ_ERROR=-4 };
int genet_probe(const struct genet_bus *,struct genet_phy *);
