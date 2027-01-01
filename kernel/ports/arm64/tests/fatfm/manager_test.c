#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "abi.h"
#include "../../../../../include/q9errno.h"
#include "../../../../../include/q9block_manager.h"
extern int64_t q9a_driver_dispatch(void *,uint64_t,uintptr_t,uintptr_t);
static unsigned char *image;static size_t length;
static unsigned writes,fail_write,reads;static uint32_t first=2048,total=131072;
static int64_t disk(void *state,uint64_t op,uintptr_t a,uintptr_t b)
{
    (void)state;(void)b;
    if(op==Q9D_BLOCK_REPORT) {
        struct q9_block_report *out=(void *)a;
        assert(out && b==sizeof(*out));
        memcpy(out->text,"card",4);
        out->length=4;
        return 0;
    }
    if(op==Q9D_BLOCK_INFO) { *(struct q9a_block_info *)a=(struct q9a_block_info){length/512,512,0};return 0; }
    if(op==Q9D_BLOCK_SYNC) return 0;
    struct q9a_block_read *r=(struct q9a_block_read *)a;
    assert(r && r->sector<length/512);
    if(op==Q9D_BLOCK_READ) { reads++;memcpy(r->buffer,image+r->sector*512,512);return 0; }
    assert(op==Q9D_BLOCK_WRITE && r->sector>=first && r->sector<first+total);
    writes++;if(fail_write && writes>=fail_write) return -1;
    memcpy(image+r->sector*512,r->buffer,512);return 0;
}
static int job(unsigned op,unsigned id,const char *name,unsigned mode,unsigned arg,unsigned value,void *data,unsigned count)
{
    struct q9a_rfm_job j={.operation=op,.path=id,.name=(char *)name,.mode=mode,.argument=arg,.value=value,
        .data=data,.data_size=count,.count=count,.permissions=0x333};
    assert(!q9a_driver_dispatch(0,Q9D_FILE_JOB,(uintptr_t)&j,sizeof(j)) && j.done);
    return j.result;
}
static int openfile(unsigned id,const char *name,unsigned mode) { return job(Q9R_OPEN,id,name,mode,0,0,0,0); }
static int closefile(unsigned id) { return job(Q9R_CLOSE,id,0,0,0,0,0,0); }
static int readfile(unsigned id,void *p,unsigned n) { return job(Q9R_READ,id,0,0,0,0,p,n); }
static int writefile(unsigned id,void *p,unsigned n) { return job(Q9R_WRITE,id,0,0,0,0,p,n); }
static int seekfile(unsigned id,unsigned pos) { return job(Q9R_SEEK,id,0,0,pos,0,0,0); }
static unsigned status(unsigned id,unsigned code)
{
    struct q9a_rfm_job j={.operation=Q9R_STATUS,.path=id,.argument=code};
    assert(!q9a_driver_dispatch(0,Q9D_FILE_JOB,(uintptr_t)&j,sizeof(j)) && !j.result);return j.value;
}
int main(int argc,char **argv)
{
    assert(argc==3);FILE *f=fopen(argv[1],"rb");assert(f);assert(!fseek(f,0,SEEK_END));length=(size_t)ftell(f);
    rewind(f);image=malloc(length);assert(image && fread(image,1,length,f)==length);fclose(f);
    const char *scenario=argv[2];
    if(!strcmp(scenario,"bad-partition")) image[446+4]=0x83;
    if(!strcmp(scenario,"bad-bpb")) image[first*512+13]=3;
    if(!strcmp(scenario,"oversize")) memset(image+first*512+32,255,4);
    if(!strcmp(scenario,"bad-fat")) memset(image+first*512+36,255,4);
    int hint=!strncmp(scenario,"hint-",5);
    uint32_t fatsz=image[first*512+36]+256U*image[first*512+37];
    uint32_t available=total-32-2*fatsz-1;
    if(hint) {
        unsigned char *fs=image+(first+1)*512;
        uint32_t count=!strcmp(scenario,"hint-zero") ? 0 :
            !strcmp(scenario,"hint-invalid") ? available+1 : available;
        for(unsigned i=0;i<4;i++) fs[488+i]=(unsigned char)(count>>(8*i));
        if(!strcmp(scenario,"hint-signature")) fs[0]=0;
        if(!strcmp(scenario,"hint-dirty")) image[(first+32)*512+7]&=~8U;
    }
    struct q9_block_manager_config config={.abi=Q9_BLOCK_MANAGER_ABI,.partition=1,.mode=3,.device="/dd",.block={0,disk}};
    if(!strcmp(scenario,"readonly")) config.mode=1;
    assert(!q9a_driver_dispatch(0,Q9D_START,(uintptr_t)&config,sizeof(config)));
    int r=openfile(0,"/dd",0x81);
    if(!strncmp(scenario,"bad-",4) || !strcmp(scenario,"oversize")) { assert(r<0 && !writes);goto done; }
    assert(!r);
    struct q9_block_report report;
    memset(&report,0xff,sizeof report);
    assert(job(Q9R_STATUS,0,0,0,Q9A_SS_BLOCK_REPORT,0,&report,4)==-225);
    assert(!job(Q9R_STATUS,0,0,0,Q9A_SS_BLOCK_REPORT,0,&report,sizeof report));
    assert(!report.status && report.length==4 && !memcmp(report.text,"card",5) && !writes);
    unsigned prior=reads;
    struct q9_volume_space space;
    int cached=job(Q9R_STATUS,0,0,0,Q9A_SS_SPACE_CACHED,0,&space,sizeof space);
    if(hint) {
        assert(cached==(!strcmp(scenario,"hint-valid") ? 0 : -Q9_ERR_EAGAIN));
        assert(reads==prior && !writes);
    }
    if(hint) {
        int rc;
        unsigned steps=0;
        do {
            unsigned before=reads;
            rc=job(Q9R_STATUS,0,0,0,Q9A_SS_SPACE_STEP,0,&space,sizeof space);
            assert(reads-before<=32 && ++steps<100);
            if(rc==-Q9_ERR_EAGAIN) {
                assert(job(Q9R_STATUS,0,0,0,Q9A_SS_SPACE_CACHED,0,&space,sizeof space)==-Q9_ERR_EAGAIN);
                if(steps==1) {
                    assert(!closefile(0));
                    assert(!openfile(0,"/dd",0x81));
                }
            }
        } while(rc==-Q9_ERR_EAGAIN);
        assert(!rc);
    } else if(!strcmp(scenario,"changed")) {
        assert(job(Q9R_STATUS,0,0,0,Q9A_SS_SPACE_STEP,0,&space,sizeof space)==-Q9_ERR_EAGAIN);
        assert(!job(Q9R_MKDIR,0,"/dd/Change",0,0,0,0,0));
        int rc;
        do rc=job(Q9R_STATUS,0,0,0,Q9A_SS_SPACE_STEP,0,&space,sizeof space);
        while(rc==-Q9_ERR_EAGAIN);
        assert(!rc && space.free_units==available-1);
        assert(!closefile(0));
        goto done;
    } else assert(!job(Q9R_STATUS,0,0,0,Q9A_SS_SPACE,0,&space,sizeof space));
    if(hint) {
        assert(space.free_units==available && !writes);
        if(!strcmp(scenario,"hint-valid")) assert(reads==prior);
        else assert(reads>=prior+fatsz-1);
        prior=reads;
        assert(!job(Q9R_STATUS,0,0,0,Q9A_SS_SPACE_CACHED,0,&space,sizeof space));
        assert(reads==prior && !writes && !closefile(0));
        goto done;
    }
    assert(space.free_units < space.total_units && space.bytes_per_unit >= 512);
    assert(job(Q9R_STATUS,0,0,0,Q9A_SS_SPACE,0,&space,4)==-225);
    assert(!closefile(0));
    if(!strcmp(scenario,"readonly")) { assert(openfile(0,"/dd/TEST",0x103)<0 && !writes);goto done; }
    unsigned char data[4096],out[4096];
    for(unsigned i=0;i<sizeof(data);i++) data[i]=(unsigned char)(i*7+11);
    if(!strcmp(scenario,"verify")) {
        assert(!openfile(0,"/dd/Q9TEST/kept.bin",1));assert(status(0,2)==sizeof(data));
        assert(readfile(0,out,sizeof(out))==sizeof(out) && !memcmp(data,out,sizeof(out)));
        assert(!closefile(0) && !writes);goto done;
    }
    if(!strcmp(scenario,"write-error")) {
        fail_write=writes+1;assert(openfile(0,"/dd/ERROR",0x103)<0);
        unsigned n=writes;assert(openfile(1,"/dd/AFTER",0x103)<0 && writes==n);goto done;
    }
    assert(!job(Q9R_MKDIR,0,"/dd/Q9TEST",0,0,0,0,0));
    assert(!openfile(0,"/dd/Q9TEST/test.bin",0x113));
    assert(writefile(0,data,1500)==1500 && status(0,2)==1500 && status(0,5)==1500);
    assert(!seekfile(0,0) && readfile(0,out,1500)==1500 && !memcmp(data,out,1500));
    assert(readfile(0,out,1)==0);
    assert(!seekfile(0,2500) && status(0,2)==1500 && status(0,5)==2500);
    assert(readfile(0,out,1)==0);assert(writefile(0,data,50)==50 && status(0,2)==2550);
    assert(!seekfile(0,1500) && readfile(0,out,1050)==1050);
    for(unsigned i=0;i<1000;i++) assert(!out[i]);assert(!memcmp(out+1000,data,50));
    assert(!job(Q9R_SETSTAT,0,0,0,2,100,0,0));assert(status(0,2)==100);
    assert(!job(Q9R_SETSTAT,0,0,0,2,2048,0,0));assert(!seekfile(0,100));
    assert(readfile(0,out,1948)==1948);for(unsigned i=0;i<1948;i++) assert(!out[i]);
    assert(!closefile(0));assert(openfile(0,"/dd/Q9TEST/test.bin",0x113)==-218);
    assert(!openfile(0,"/dd/Q9TEST/test.bin",0x123));
    assert(status(0,5)==2048 && writefile(0,data,13)==13 && status(0,2)==2061);
    assert(!closefile(0));
    assert(!openfile(0,"/dd/Q9TEST/test.bin",0x41));assert(openfile(1,"/dd/Q9TEST/TEST.BIN",1)==-253);
    assert(job(Q9R_REMOVE,0,"/dd/Q9TEST/test.bin",0,0,0,0,0)<0);assert(!closefile(0));
    assert(!openfile(0,"/dd/Q9TEST/test.bin",0x103));assert(status(0,2)==0);
    const char line[]="one\rtwo\r";
    assert(job(Q9R_WRITLN,0,0,0,0,0,(void *)line,8)==4);
    assert(writefile(0,(void *)(line+4),4)==4);assert(!seekfile(0,0));
    assert(job(Q9R_READLN,0,0,0,0,0,out,20)==4 && !memcmp(out,"one\r",4));
    assert(!closefile(0));
    assert(!openfile(0,"/dd/Q9TEST/Long filename.txt",0x103));assert(writefile(0,data,700)==700);assert(!closefile(0));
    assert(!openfile(0,"/dd/Q9TEST/A filename longer than the OS9 directory record.txt",0x103));assert(!closefile(0));
    assert(!openfile(0,"/dd/Q9TEST",0x81));
    unsigned entries=0;
    while((r=readfile(0,out,7))>0) {
        assert(r==7 && readfile(0,out+7,25)==25);entries++;
        uint32_t id=(uint32_t)out[29]<<16|(uint32_t)out[30]<<8|out[31];unsigned char fd[256];
        assert(!job(Q9R_INFO,0,0,0,id,0,fd,256));assert(fd[8]==1);
    }
    assert(r==0 && entries==3 && status(0,2)==96);
    assert(!seekfile(0,32) && readfile(0,out,32)==32);assert(seekfile(0,1)<0);
    assert(!closefile(0));
    assert(job(Q9R_REMOVE,0,"/dd/Q9TEST",0,0,0,0,0)<0);
    assert(job(Q9R_REMOVE,0,"/dd/Q9TEST",0x80,0,0,0,0)<0);
    assert(!job(Q9R_REMOVE,0,"/dd/Q9TEST/test.bin",0,0,0,0,0));
    assert(!job(Q9R_MKDIR,0,"/dd/Q9TEST/empty",0,0,0,0,0));
    assert(!job(Q9R_REMOVE,0,"/dd/Q9TEST/empty",0x80,0,0,0,0));
    assert(!openfile(0,"/dd/Q9TEST/kept.bin",0x103));assert(writefile(0,data,sizeof(data))==sizeof(data));assert(!closefile(0));
    f=fopen(argv[1],"wb");assert(f && fwrite(image,1,length,f)==length && !fclose(f));
 done:
    free(image);printf("FAT32 %s passed (%u sector writes)\n",scenario,writes);return 0;
}
