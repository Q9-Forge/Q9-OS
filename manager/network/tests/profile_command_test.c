/* Exercise the native command with a synthetic authenticated record. */
#include <assert.h>
#include <string.h>
#include <stdio.h>
#define Q9A_COMMAND (-32)
#include "../native/command.c"
static uint8_t disk[Q9_PROFILE_SIZE],record[Q9_PROFILE_SIZE];
static unsigned waits;
static unsigned remaining,offset,file_size;
static int exists,former,directory,fail,corrupt,writes,joined,verified,connected,refused,background,pauses;
static int radio_fail,join_fail;
int32_t q9_open(const char *name,uint16_t mode)
{
    assert(mode==Q9_READ);
    if(!strcmp(name,"/dd/" Q9_43456_FW)) remaining=Q9_43456_FW_SIZE;
    else if(!strcmp(name,"/dd/" Q9_43456_NV)) remaining=Q9_43456_NV_SIZE;
    else if(!strcmp(name,"/dd/" Q9_43456_CLM)) remaining=Q9_43456_CLM_SIZE;
    if(remaining) {file_size=remaining;return 7;}
    if(!strcmp(name,Q9_WIFI_FORMER_PATH)) { assert(!exists);return former?5:-Q9_ERR_PNNF; }
    assert(!strcmp(name,Q9_WIFI_NATIVE_PATH));
    return exists?5:-Q9_ERR_PNNF;
}
int32_t q9_create(const char *name,uint16_t mode,uint32_t perm)
{
    assert(!strcmp(name,Q9_WIFI_NATIVE_PATH) && mode==(Q9_WRITE|Q9A_MODE_EXCL) && perm==3);
    assert(!exists && directory);
    return 6;
}
int32_t q9_makdir(const char *name,uint16_t mode,uint32_t perm)
{
    assert(!strcmp(name,Q9_NETWORK_DIR) && mode==Q9_WRITE && perm==Q9A_PERM_DEFAULT);
    if(directory) return -Q9_ERR_CEF;
    directory=1;
    return 0;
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
int32_t q9_close(uint32_t fd)
{
    assert(fd==5 || fd==6 || fd==7);
    if(fd==7 && !radio_fail) assert(!remaining);
    remaining=0;
    return 0;
}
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
        if(!c->offset) offset=0; /* a new attempt starts over */
        assert(c->offset==offset && c->length && c->length<=sizeof c->bytes);
        if(offset+c->length==Q9_43456_FW_SIZE+Q9_43456_NV_SIZE+Q9_43456_CLM_SIZE && waits<3)
            return -Q9_ERR_EAGAIN;
        offset+=c->length;
        if(radio_fail && offset>=Q9_43456_FW_SIZE) return -Q9_ERR_NOTRDY;
        return 0;
    }
    assert(fd==4 && code==Q9_SS_WIFI_PROFILE && !memcmp(buf,record,sizeof record));
    if(offset && waits<5) return -Q9_ERR_EAGAIN;
    if(join_fail) return -Q9_ERR_NOTRDY;
    joined++;
    return 0;
}
void q9_putln(uint32_t fd,const char *text)
{
    if(strstr(text,"verified")) { assert(fd==1);verified++; }
    else if(!strcmp(text,"Wi-Fi connected")) { assert(fd==1);connected++; }
    else if(strstr(text,"did not start")) { assert(fd==2);refused++; }
    else { assert(fd==2 && strstr(text,"background"));background++; }
}
int32_t q9_sleep(uint32_t ticks)
{
    if(ticks==RADIO_PAUSE) { pauses++;if(radio_fail) radio_fail--; }
    else { assert(ticks==2);waits++; }
    return 0;
}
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
    assert(waits==5 && connected==2);
    assert(offset==Q9_43456_FW_SIZE+Q9_43456_NV_SIZE+Q9_43456_CLM_SIZE);
    radio_fail=2; /* the third attempt works */
    assert(!wifi_join(4,0,1) && joined==3 && pauses==2 && !refused);
    radio_fail=9;pauses=0;
    assert(wifi_join(4,0,1)==-Q9_ERR_NOTRDY && joined==3 && pauses==2 && refused==1);
    radio_fail=0;join_fail=1;
    assert(wifi_join(4,0,1)==-Q9_ERR_NOTRDY && background==1 && connected==3);
    join_fail=0;
    exists=0;
    assert(wifi_join(4,0,1)==-Q9_ERR_PNNF);
    former=1; /* a card from before the network directory */
    assert(!wifi_join(4,0,1) && joined==4 && writes==1);
    assert(wifi_join(4,1,0)==-Q9_ERR_CEF && writes==1);
    former=0;
    corrupt=1;
    assert(wifi_join(4,1,0)<0 && verified==1);
    puts("PASS profile save, positive GetStat, readback, no replacement and reuse");
}
