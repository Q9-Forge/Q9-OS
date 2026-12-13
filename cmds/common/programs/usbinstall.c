/* User-space SD installer over the existing console/USB path. The transport is
 * printable hex so SCF's interrupt characters cannot alter file contents. */
#ifdef Q9_INSTALL_TEST
#include "install_test_api.h"
#else
#include <programs/user.h>
#endif
#include "scf_options.h"
#ifndef Q9_INSTALL_TEST
/* Freestanding program: aggregate initialization can emit this helper. */
void *memset(void *destination,int value,size_t size)
{
    unsigned char *p=destination;for(size_t i=0;i<size;i++) p[i]=(unsigned char)value;return destination;
}
#endif
static int console=-1;
static int emit(const char *text)
{ return call3(Q9A_I_WRITE,console,(uintptr_t)text,length(text)).value==(int64_t)length(text)?0:-1; }
static int line(char text[256])
{
    int64_t n=call3(Q9A_I_READLN,console,(uintptr_t)text,255).value;
    if(n<=0 || n>255 || text[n-1]!=13) return -1;
    text[n-1]=0;return (int)n-1;
}
static int digit(unsigned char c)
{ return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:-1; }
static int hex32(const char *p,uint32_t *out)
{
    uint32_t n=0;
    for(unsigned i=0;i<8;i++) { int d=digit(p[i]);if(d<0) return -1;n=(n<<4)|(unsigned)d; }
    *out=n;return 0;
}
static uint32_t crc_step(uint32_t crc,const unsigned char *p,size_t size)
{
    while(size--) { crc^=*p++;for(unsigned i=0;i<8;i++) crc=(crc>>1)^(0xedb88320U&(0U-(crc&1))); }
    return crc;
}
static uint32_t crc32(const unsigned char *p,size_t size)
{ return ~crc_step(~0U,p,size); }
static void copy(char *out,const char *in) { while((*out++=*in++)) {} }
static void append(char *out,const char *tail) { copy(out+length(out),tail); }
static int component(const char *p,size_t n)
{
    if(!n || n>24) return 0;
    for(size_t i=0;i<n;i++) if(!((p[i]>='a'&&p[i]<='z') || (p[i]>='A'&&p[i]<='Z') ||
        (p[i]>='0'&&p[i]<='9') || p[i]=='_' || p[i]=='-')) return 0;
    return 1;
}
static int rename_at(int dir,const char *old,const char *next)
{
    struct q9a_rename r={0};copy(r.old_name,old);copy(r.new_name,next);
    return (int)call4(Q9A_I_SETSTT,dir,Q9A_SS_RENAME,(uintptr_t)&r,sizeof(r)).value;
}
static int remove_file(const char *name)
{ int64_t n=call(Q9A_I_DELETE,(uintptr_t)name,0).value;return n==-216?0:(int)n; }
/* The acknowledgement is also a single-line progress display on /term.
 * Carriage returns refresh that line without scrolling the HDMI console. */
static int received(const char *name,unsigned percent)
{
    char text[128],number[5];
    number[0]=percent>=100?'1':' ';
    number[1]=percent>=10?(char)('0'+percent/10%10):' ';
    number[2]=(char)('0'+percent%10);number[3]='%';number[4]=0;
    copy(text,"\rReceiving ");append(text,name);append(text,": ");append(text,number);append(text,"\r");
    return emit(text);
}
static int install_file(const char *header)
{
    uint32_t size,crc;char parent[32],name[64],temp[96],old[96],dest[96],leaf_temp[64],leaf_old[64],text[256];
    int file=-1,dir=-1,result=-1;unsigned char *data=0;uint32_t allocated=0;
    if(length(header)<24 || header[0]!='F'||header[1]!='I'||header[2]!='L'||header[3]!='E'||header[4]!=' ' ||
       header[13]!=' ' || header[22]!=' ' || hex32(header+5,&size) || hex32(header+14,&crc) ||
       !size || size>0x200000) return -1;
    const char *target=header+23;
    size_t len=length(target);
    /* Expanded AGI volumes can exceed one MiB. Other file limits stay unchanged. */
    if(size>0x100000 && !(len>10 && equal(target+len-4,".agi") &&
                          target[0]=='G' && target[1]=='A' && target[2]=='M' &&
                          target[3]=='E' && target[4]=='S' && target[5]=='/')) return -1;
    if(equal(target,"q9boot") || equal(target,Q9_INSTALL_IMAGE)) { copy(parent,"/dd");copy(name,target); }
    else if(target[0]=='C'&&target[1]=='M'&&target[2]=='D'&&target[3]=='S'&&target[4]=='/'&&component(target+5,len-5)) {
        copy(parent,"/dd/CMDS");copy(name,target+5);
    } else if(len>8 && target[0]=='S' && target[1]=='C' && target[2]=='R' && target[3]=='I' &&
              target[4]=='P' && target[5]=='T' && target[6]=='S' && target[7]=='/' && component(target+8,len-8)) {
        copy(parent,"/dd/SCRIPTS");copy(name,target+8);
    } else if(len>9 && target[0]=='G' && target[1]=='A' && target[2]=='M' &&
              target[3]=='E' && target[4]=='S' && target[5]=='/' &&
              ((equal(target+len-3,".z3") && component(target+6,len-9)) ||
               (len>10 && equal(target+len-4,".agi") && component(target+6,len-10)))) {
        copy(parent,"/dd/GAMES");copy(name,target+6);
    } else if(equal(target,"SYS/CURSORS/arrow.cur") || equal(target,"SYS/CURSORS/resize.cur") || equal(target,"SYS/CURSORS/edges.cur") || (len>14 && target[0]=='S' && target[1]=='Y' && target[2]=='S' && target[3]=='/' &&
              target[4]=='F' && target[5]=='O' && target[6]=='N' && target[7]=='T' &&
              target[8]=='S' && target[9]=='/' && equal(target+len-4,".fnt") && component(target+10,len-14))) {
        if(equal(target,"SYS/CURSORS/arrow.cur") || equal(target,"SYS/CURSORS/resize.cur") || equal(target,"SYS/CURSORS/edges.cur")) {
            copy(parent,"/dd/SYS/CURSORS");copy(name,target+12);
        } else {
            copy(parent,"/dd/SYS/FONTS");copy(name,target+10);
        }
        int sys=(int)call(Q9A_I_OPEN,(uintptr_t)"/dd/SYS",1|Q9A_MODE_DIR).value;
        if(sys>=0) call(Q9A_I_CLOSE,sys,0);
        else if(sys!=-216 || call4(Q9A_I_MAKDIR,(uintptr_t)"/dd/SYS",2,0x333,0).value) return -1;
    } else if(equal(target,"SYS/walk.ike")) {
        copy(parent,"/dd/SYS");copy(name,"walk.ike");
    } else if(equal(target,"startup")) {
        copy(parent,"/dd");copy(name,"startup");
    } else return -1;
    copy(dest,parent);append(dest,"/");append(dest,name);
    copy(leaf_temp,name);append(leaf_temp,".new");copy(leaf_old,name);append(leaf_old,".old");
    copy(temp,dest);append(temp,".new");copy(old,dest);append(old,".old");
    dir=(int)call(Q9A_I_OPEN,(uintptr_t)parent,1|Q9A_MODE_DIR).value;
    if(dir==-216 && (equal(parent,"/dd/SYS") || equal(parent,"/dd/SYS/CURSORS") || equal(parent,"/dd/SYS/FONTS") || equal(parent,"/dd/SCRIPTS") || equal(parent,"/dd/GAMES"))) {
        if(call4(Q9A_I_MAKDIR,(uintptr_t)parent,2,0x333,0).value) goto out;
        dir=(int)call(Q9A_I_OPEN,(uintptr_t)parent,1|Q9A_MODE_DIR).value;
    }
    if(dir<0) goto out;
    /* Capability check without changing any file: invalid leaf names must be
     * rejected by the new manager (older managers return unsupported). */
    if(rename_at(dir,".",".")!=-215) goto out;
    /* Compare the actual SD contents, never a host-side timestamp/cache. */
    file=(int)call(Q9A_I_OPEN,(uintptr_t)dest,1).value;
    if(file>=0) {
        int64_t existing=call(Q9A_I_GETSTT,file,Q9A_SS_SIZE).value;
        if(existing<0) goto out;
        uint32_t actual=~0U;
        if(existing==size) {
            unsigned char block[4096];
            for(uint32_t at=0;at<size;) {
                unsigned n=size-at;if(n>sizeof(block)) n=sizeof(block);
                if(call3(Q9A_I_READ,file,(uintptr_t)block,n).value!=n) goto out;
                actual=crc_step(actual,block,n);at+=n;
            }
        }
        int64_t status=call(Q9A_I_CLOSE,file,0).value;file=-1;
        if(status) goto out;
        if(existing==size && ~actual==crc) { result=emit("Q9INSTALL SAME\r\n");goto out; }
    } else if(file!=-216) goto out;
    struct result memory=request_memory(size,0);if(memory.value<=0) goto out;
    data=(void *)(uintptr_t)memory.value;allocated=(uint32_t)memory.extra;
    if(emit("Q9INSTALL SEND\r\n")) goto out;
    for(uint32_t at=0;at<size;) {
        unsigned n=size-at;if(n>120) n=120;
        if(line(text)!=(int)n*2) goto out;
        for(unsigned i=0;i<n;i++) {
            int a=digit(text[i*2]),b=digit(text[i*2+1]);if(a<0||b<0) goto out;
            data[at+i]=(unsigned char)((a<<4)|b);
        }
        at+=n;if(received(target,(unsigned)((uint64_t)at*100/size))) goto out;
    }
    if(crc32(data,size)!=crc) goto out;
    /* Receive and check in RAM before touching disk, then verify a closed
     * temporary file byte-for-byte before any live filename changes. */
    file=(int)call4(Q9A_I_CREATE,(uintptr_t)temp,2,0x333,0).value;if(file<0) goto out;
    for(uint32_t at=0;at<size;) {
        unsigned n=size-at;if(n>4096) n=4096;
        if(call3(Q9A_I_WRITE,file,(uintptr_t)(data+at),n).value!=n) goto out;
        at+=n;
    }
    int64_t closed=call(Q9A_I_CLOSE,file,0).value;file=-1;if(closed) goto out;
    file=(int)call(Q9A_I_OPEN,(uintptr_t)temp,1).value;if(file<0) goto out;
    if(call(Q9A_I_GETSTT,file,Q9A_SS_SIZE).value!=size) goto out;
    unsigned char check[4096];
    for(uint32_t at=0;at<size;) {
        unsigned n=size-at;if(n>sizeof(check)) n=sizeof(check);
        if(call3(Q9A_I_READ,file,(uintptr_t)check,n).value!=n) goto out;
        for(unsigned i=0;i<n;i++) if(check[i]!=data[at+i]) goto out;
        at+=n;
    }
    closed=call(Q9A_I_CLOSE,file,0).value;file=-1;if(closed) goto out;
    if(emit("\r\nQ9INSTALL VERIFIED\r\n") || line(text)<0 || !equal(text,"COMMIT")) goto out;
    if(remove_file(old)) goto out;
    int moved=rename_at(dir,name,leaf_old);
    if(moved && moved!=-216) goto out;
    if(rename_at(dir,leaf_temp,name)) {
        if(!moved && rename_at(dir,leaf_old,name)) emit("Q9INSTALL RECOVER FROM .old\r\n");
        goto out;
    }
    result=emit("Q9INSTALL INSTALLED\r\n");
out:
    if(file>=0) (void)call(Q9A_I_CLOSE,file,0);
    if(dir>=0) (void)call(Q9A_I_CLOSE,dir,0);
    if(data) (void)return_memory(data,allocated);
    return result;
}
int q9a_program(const char *args)
{
    (void)args;char text[256];struct q9a_scf_path_options options;
    console=(int)call(Q9A_I_OPEN,(uintptr_t)"/t0",3).value;
    if(console<0) console=(int)call(Q9A_I_OPEN,(uintptr_t)"/term",3).value;
    if(console<0) return 1;
    if(call4(Q9A_I_GETSTT,console,Q9A_SS_PATHOPT,(uintptr_t)&options,sizeof(options)).value) goto failed;
    options.pd_echo=0;options.pd_case=0;
    if(call4(Q9A_I_SETSTT,console,Q9A_SS_PATHOPT,(uintptr_t)&options,sizeof(options)).value) goto failed;
    put("USB SD install: start the Mac installer. Ctrl-C cancels.\r\n");
    if(line(text)<0 || !equal(text,"HELLO") || emit("Q9INSTALL READY 4\r\n")) goto failed;
    for(;;) {
        if(line(text)<0) goto failed;
        if(equal(text,"DONE") || equal(text,"BOOT")) {
            int boot=equal(text,"BOOT");
            if(emit("Q9INSTALL DONE\r\n")) goto failed;
            /* Wait until the host has actually seen DONE before switching
             * CDC into the RAM updater's quiet transport mode. */
            if(boot && (line(text)<0 || !equal(text,"GO"))) goto failed;
            (void)call(Q9A_I_CLOSE,console,0);console=-1;
            if(boot) return call(Q9A_POWER,2,0).value?1:0;
            return 0;
        }
        if(install_file(text)) goto failed;
    }
failed:
    (void)emit("\r\nQ9INSTALL ERROR\r\n");
    if(console>=0) (void)call(Q9A_I_CLOSE,console,0);
    put("SD install stopped. Prior files remain as .old after replacement.\r\n");return 1;
}
