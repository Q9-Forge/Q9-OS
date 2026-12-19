#pragma once
/* One alias and the four existing connect arguments per line. */
static int lookup_host(const char *name,unsigned len,char *result,unsigned *length)
{
    int f=q9_open("/dd/SYS/sshconfig",Q9_READ);
    if(f<0 || !len) { if(f>=0) q9_close(f);return -1; }
    char line[160],chunk[256];
    unsigned used=0,size=0;
    int found=0;
    if(q9_getstat(f,Q9A_SS_SIZE,&size) || size>16384) goto fail;
    for(unsigned i=0;i<=size;i++) {
        char c='\r';
        if(i<size) {
            unsigned off=i%sizeof chunk;
            unsigned want=size-i<sizeof chunk?size-i:sizeof chunk;
            if(!off && q9_read(f,chunk,want)!=(int)want) goto fail;
            c=chunk[off];
        }
        if(c!='\r' && c!='\n') {
            if(used==sizeof line || c<32 || c>126) goto fail;
            line[used++]=c;
        } else {
            if(used>len && line[len]==' ' && equaln(line,name,len)) {
                if(found) goto fail;
                *length=used-len-1;
                memcpy(result,line+len+1,*length);
                found=1;
            }
            used=0;
        }
    }
    return q9_close(f) || !found?-1:0;
fail:
    q9_close(f);return -1;
}
static int parse_copy(const char *s,unsigned n,struct copy_paths *p,
                      const char **alias,unsigned *alen)
{
    unsigned at=0;
    *alen=0;
    for(unsigned i=0;i<2;i++) {
        while(at<n && s[at]==' ') at++;
        unsigned start=at;
        char *dst=p->local;
        while(at<n && s[at]!=' ') {
            if(s[at]==':') {
                if(*alen || at==start) return -1;
                *alias=s+start;*alen=at-start;start=at+1;
                dst=p->remote;p->upload=i;
            }
            at++;
        }
        if(at==start || at-start>=sizeof p->local) return -1;
        memcpy(dst,s+start,at-start);dst[at-start]=0;
    }
    if(!*alen || at!=n) return -1;
    char *src=p->upload?p->local:p->remote,*dst=p->upload?p->remote:p->local;
    unsigned pos=textlen(dst),leaf=textlen(src);
    if(src[leaf-1]=='/') return -1;
    while(leaf && src[leaf-1]!='/') leaf--;
    if(dst[pos-1]=='/') {
        unsigned count=textlen(src+leaf);
        if(pos+count>=sizeof p->local || (count==1 && src[leaf]=='.') ||
           (count==2 && equaln(src+leaf,"..",2))) return -1;
        memcpy(dst+pos,src+leaf,count+1);
    }
    return 0;
}
