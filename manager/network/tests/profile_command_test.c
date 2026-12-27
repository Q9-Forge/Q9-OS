/* Exercise the native command with a synthetic authenticated record. */
#include <assert.h>
#include <string.h>
#include <stdio.h>
#define Q9A_COMMAND (-32)
#include "../native/command.c"
static uint8_t disk[Q9_PROFILE_SIZE],record[Q9_PROFILE_SIZE];
static unsigned waits;
static unsigned remaining,offset,file_size;
static int exists,fail,corrupt,writes,joined,verified;
int32_t q9_open(const char *name,uint16_t mode)
{
    assert(mode==Q9_READ);
    if(!strcmp(name,"/dd/" Q9_43456_FW)) remaining=Q9_43456_FW_SIZE;
    else if(!strcmp(name,"/dd/" Q9_43456_NV)) remaining=Q9_43456_NV_SIZE;
    else if(!strcmp(name,"/dd/" Q9_43456_CLM)) remaining=Q9_43456_CLM_SIZE;
    else assert(!strcmp(name,Q9_WIFI_NATIVE_PATH));
    if(remaining) {file_size=remaining;return 7;}
    return exists?5:-Q9_ERR_PNNF;
}
int32_t q9_create(const char *name,uint16_t mode,uint32_t perm)
{
    assert(!strcmp(name,Q9_WIFI_NATIVE_PATH) && mode==(Q9_WRITE|Q9A_MODE_EXCL) && perm==3);
    assert(!exists);
    return 6;
}
int32_t q9_read(uint32_t fd,void *buf,uint32_t len)
{
    if(fd==7) {
        assert(len && len<=remaining);
        memset(buf,1,len);
        remaining-=len;
        return len;
    }
    assert(fd==5 && len>sizeof disk);
    memcpy(buf,disk,sizeof disk);
    if(corrupt) ((uint8_t *)buf)[20]^=1;
    return sizeof disk;
}
int32_t q9_write(uint32_t fd,const void *buf,uint32_t len)
{
    assert(fd==6 && len==sizeof disk);
    memcpy(disk,buf,len);
    writes++;exists=1;
    return len;
}
int32_t q9_close(uint32_t fd) {assert(fd==5 || fd==6 || (fd==7 && !remaining));return 0;}
int32_t q9_power(uint32_t op) { assert(op==7);return 0; }
int32_t q9_getstat(uint32_t fd,uint16_t code,void *buf)
{
    if(fd==7 && code==Q9A_SS_SIZE) { *(unsigned *)buf=file_size;return 0; }
    assert(fd==4 && code==Q9_SS_WIFI_PROFILE);
    if(fail) return -Q9_ERR_NOTRDY;
    memcpy(buf,record,sizeof record);
    return sizeof record;
}
int32_t q9_setstat(uint32_t fd,uint16_t code,const void *buf)
{
    if(fd==4 && code==Q9_SS_WIFI_CHUNK) {
        const struct q9_wifi_chunk *c=buf;
        assert(c->offset==offset && c->length && c->length<=sizeof c->bytes);
        if(offset+c->length==Q9_43456_FW_SIZE+Q9_43456_NV_SIZE+Q9_43456_CLM_SIZE && waits<3)
            return -Q9_ERR_EAGAIN;
        offset+=c->length;
        return 0;
    }
    assert(fd==4 && code==Q9_SS_WIFI_PROFILE && !memcmp(buf,record,sizeof record));
    if(offset && waits<5) return -Q9_ERR_EAGAIN;
    joined++;
    return 0;
}
void q9_putln(uint32_t fd,const char *text)
{
    assert(fd==1 && strstr(text,"verified"));verified++;
}
int32_t q9_sleep(uint32_t ticks) { assert(ticks==2);waits++;return 0; }
void q9_puts(uint32_t fd,const char *s) {(void)fd;(void)s;}
void q9_putu32(uint32_t fd,uint32_t value) {(void)fd;(void)value;}
int main(void)
{
    assert(q9_profile_pack(record,(const uint8_t *)"test",4,(uint8_t[32]){1}));
    fail=1;
    assert(wifi_join(4,1,0)<0 && !writes);
    fail=0;
    assert(!wifi_join(4,1,0) && writes==1 && verified==1);
    assert(wifi_join(4,1,0)==-Q9_ERR_CEF && writes==1);
    assert(!wifi_join(4,0,0) && joined==1 && writes==1);
    assert(!wifi_join(4,0,1) && joined==2 && writes==1);
    assert(waits==5);
    assert(offset==Q9_43456_FW_SIZE+Q9_43456_NV_SIZE+Q9_43456_CLM_SIZE);
    exists=0;
    assert(wifi_join(4,0,1)==-Q9_ERR_PNNF);
    corrupt=1;
    assert(wifi_join(4,1,0)<0 && verified==1);
    puts("PASS profile save, positive GetStat, readback, no replacement and reuse");
}
