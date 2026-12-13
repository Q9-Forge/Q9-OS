/* Initial format only. Require the full unique partition GUID as confirmation. */
#include "q9rt.h"
#include "q9media.h"

static int format(const char *args, unsigned len)
{
    while (len && (*args==' ' || *args=='\t')) { ++args;--len; }
    unsigned n=0;
    while (n<len && args[n] && args[n]!='\r' && args[n]!='\n') ++n;
    int fd=q9_open("/q9@",n?Q9_WRITE:Q9_READ);
    if (fd<0) return -fd;
    struct q9_volume_id id;
    int rc=q9_getstat(fd,Q9_SS_VOLUME_ID,&id);
    if (!rc) {
        char text[37];
        unsigned k=0;
        for (unsigned i=0;i<16;i++) {
            if (i==4 || i==6 || i==8 || i==10) text[k++]='-';
            unsigned v=id.guid[i<4?3-i:i<8?i^1:i];
            text[k++]="0123456789abcdef"[v>>4];
            text[k++]="0123456789abcdef"[v&15];
        }
        text[k]=0;
        if (!n) {
            q9_puts(1,"/q9 partition ID ");
            q9_puts(1,text);
            q9_puts(1,"\rNo changes. Initial FAT32 format requires this ID as the argument.\r");
        } else {
            if (n!=36) rc=-225;
            for (unsigned i=0;!rc && i<36;i++) {
                char c=args[i];
                if (c>='A' && c<='F') c+='a'-'A';
                if (c!=text[i]) rc=-225;
            }
            if (!rc) rc=q9_setstat(fd,Q9_SS_FORMAT_Q9,&id);
            if (!rc) q9_puts(1,"FAT32 mounted on /q9\r");
            else q9_puts(1,"Format failed or refused\r");
        }
    }
    q9_close(fd);
    return -rc;
}

int32_t q9_main(void *state, const Q9X_ForkParam *fp)
{
    (void)state;
    return fp && fp->params ? format(fp->params,fp->param_size) : format("",0);
}
