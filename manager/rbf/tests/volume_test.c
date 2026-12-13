/* Exercise the same disk code with ordinary host addresses and no Q9 kernel. */
#include <stdint.h>
#include <string.h>
#include <assert.h>
#include <stdio.h>

typedef struct { uint8_t sectors[16][512]; } rbf_device;
static uint32_t sec_read(rbf_device *device, uint32_t sector, uint8_t *bytes)
{
    if (sector >= 16) return 225;
    memcpy(bytes,device->sectors[sector],512);
    return 0;
}
static uint32_t sec_write(rbf_device *device, uint32_t sector, const uint8_t *bytes)
{
    if (sector >= 16) return 225;
    memcpy(device->sectors[sector],bytes,512);
    return 0;
}
#include "../rbf_common/volume.h"

int main(void)
{
    rbf_device disk = {0};
    uint8_t *header = disk.sectors[0];
    uint32_t total, map, root, cluster, id, length;
    const char *leaf;
    assert(read_vol_info(&disk,&total,&map,&root,&cluster)==Q9_ERR_PNNF);
    put_be24(header,0,16);
    put_be16(header,4,2);
    put_be24(header,8,2);
    disk.sectors[1][0] = 0xe0;
    disk.sectors[2][0] = Q9RBF_ATT_DIR;
    assert(!read_vol_info(&disk,&total,&map,&root,&cluster));
    assert(total==16 && map==2 && root==2 && cluster==1);
    for (unsigned n=0; n<17; n++) {
        char name[8];
        int size=snprintf(name,sizeof(name),"Item%u",n);
        assert(!dir_add(&disk,total,map,cluster,root,name,size,n+100));
    }
    assert(!rbf_walk(&disk,root,"item16",0,&id,0,0) && id==116);
    assert(!rbf_walk(&disk,root,"Item1/leaf",1,&id,&leaf,&length));
    assert(id==101 && length==4 && !strcmp(leaf,"leaf"));
    assert(rbf_walk(&disk,root,"Item",0,&id,0,0)==Q9_ERR_PNNF);
    assert(rbf_walk(&disk,root,"abcdefghijklmnopqrstuvwxyz123",1,&id,&leaf,&length)==Q9_ERR_BPNAM);
    assert(!bitmap_alloc(&disk,total,map,cluster,&id) && id==5);
    assert(!bitmap_free(&disk,total,cluster,id));
    assert(!bitmap_alloc(&disk,total,map,cluster,&id) && id==5);
    /* two sectors per bitmap bit: bits 0-5 are used, so the next cluster is bit 6 = sector 12;
     * freeing its second sector frees the whole cluster */
    assert(!bitmap_alloc(&disk,total,map,2U,&id) && id==12);
    assert(!bitmap_free(&disk,total,2U,13U));
    assert(!bitmap_alloc(&disk,total,map,2U,&id) && id==12);
    assert(dir_find(&disk,16,"bad",3,&id,0,0)==225);
    return 0;
}
