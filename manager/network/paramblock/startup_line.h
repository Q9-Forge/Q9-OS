#pragma once
#include "publish_file.h"

/* Match only the complete managed line. Leave other startup commands intact. */
static int startup_line(int enable,const char *line,uint8_t *received,int *changed)
{
    static const struct destination d={"/dd","startup","/dd/startup",
        "/dd/startup.new","/dd/startup.old",0};
    unsigned len=q9_strlen(line);
    *changed=0;
    int old=read_installed(d.path);
    if(old<0) return -old;
    unsigned n=old,at=0;
    if(verify_buffer[n-1]!='\r' || n>sizeof verify_buffer-len) return Q9_ERR_PARAM;
    while(at<n) {
        if(n-at>=len && equal(verify_buffer+at,line,len)) break;
        while(at<n && verify_buffer[at++]!='\r') {}
    }
    if((at<n)==enable) return 0;
    memcpy(received,verify_buffer,at);
    if(enable) {
        memcpy(received+n,line,len);
        n+=len;
    } else {
        n-=len;
        memcpy(received+at,verify_buffer+at+len,n-at);
    }
    int rc=publish_verified(&d,received,n,old);
    if(!rc) *changed=1;
    return rc;
}
