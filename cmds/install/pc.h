/* Legacy BIOS binding. FATFM resolves allocated extents. The AHCI driver
 * validates the selected slice again before a compare-and-switch. */
#if INSTALL_BITS == 64
#define INSTALL_ROOT ROOT "/Q9X64"
#define TARGET "x86-64"
#else
#define INSTALL_ROOT ROOT
#define TARGET "x86"
#endif
static int raw_read(void *ctx,uint64_t lba,void *p)
{
    struct q9_sector r;
    r.lba=lba;
    if(q9_getstat(*(int *)ctx,Q9_SS_SECTOR,&r)) return -1;
    memcpy(p,r.data,512);
    return 0;
}
static int discover(struct job *j,char *text)
{
    int fd=q9_open("/hd0@",Q9_READ);
    struct q9_media m;
    CHECK(fd>=0);
    int bad=q9_getstat(fd,Q9_SS_MEDIA,&m) || m.sector_size!=512 ||
        q9_find_slice(raw_read,&fd,m.sectors,&j->slice) ||
        j->slice.start+j->slice.count>UINT32_MAX || raw_read(&fd,0,j->change.before);
    CHECK(!q9_close(fd) && !bad);
    fd=q9_open(ROOT "@",Q9_READ);
    CHECK(fd>=0);
    bad=q9_getstat(fd,Q9_SS_VOLUME_ID,&j->change.id);
    CHECK(!q9_close(fd) && !bad && equal(j->slice.guid,j->change.id.guid,16));
    unsigned k=0;
    for(unsigned i=0;i<16;i++) {
        if(i==4 || i==6 || i==8 || i==10) text[k++]='-';
        unsigned v=j->slice.guid[i<4?3-i:i<8?i^1:i];
        text[k++]="0123456789abcdef"[v>>4];
        text[k++]="0123456789abcdef"[v&15];
    }
    text[k]=0;
    uint8_t blank[440]={0};
    CHECK(equal(j->change.before,blank,440) ||
          (equal(j->change.before,install_stub,252) && equal(j->change.before+436,"Q9HD",4)));
    CHECK(equal(j->change.before+462,blank,48));
    return 0;
}
static int runs(struct job *j,unsigned *cursor,const char *file,unsigned off,unsigned count)
{
    int fd=q9_open(file,Q9_READ);
    CHECK(fd>=0);
    while(count) {
        struct q9_file_run r={off,0,0};
        if(q9_getstat(fd,Q9_SS_FILE_RUN,&r) || !r.count) break;
        unsigned n=r.count<count?r.count:count;
        if((uint64_t)r.sector+n>j->slice.count) break;
        unsigned start=(uint32_t)j->slice.start+r.sector;
        uint8_t *p=j->change.code+*cursor;
        if(*cursor>256 && q9_getle32(p-6,0)+q9_getle16(p-2,0)==start)
            q9_putle16(p-2,0,q9_getle16(p-2,0)+n);
        else {
            if(*cursor>=436) break;
            q9_putle32(p,0,start);
            q9_putle16(p,4,n);
            *cursor+=6;
        }
        count-=n;off+=n;
    }
    return q9_close(fd)<0 || count?-1:0;
}
static int plan(struct job *j)
{
    struct entry *bios=j->files,*ram=bios+1;
    const unsigned prefix=161; /* 31 stage sectors, 2 manifest, 128 loader */
    unsigned cursor=256;
    CHECK(bios->size>prefix*512 && !(bios->size%512) && ram->size==2097152 && !unpack(j,bios));
    memcpy(j->change.code,install_stub,440);
    q9_putle32(j->change.code,252,crc(j->data,31*512));
    CHECK(!runs(j,&cursor,bios->name,0,prefix) && !runs(j,&cursor,ram->name,0,4096) &&
          !runs(j,&cursor,bios->name,prefix,bios->size/512-prefix));
    return 0;
}
static int activate(struct job *j)
{
    if(equal(j->change.before,j->change.code,440)) return 0;
    int fd=j->volume;
    int rc=q9_setstat(fd,Q9_SS_BOOT_SWITCH,&j->change);
    if(rc) {say("BIOS activation error ");q9_putu32(1,-rc);say("\r");}
    return rc?-1:0;
}
