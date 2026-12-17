#include "q9pty.h"
#define CHECK(x) do { if(!(x)) { q9_putln(2,"PTY failed " #x);return Q9_ERR_NOTRDY; } } while(0)
int32_t q9_main(void *state,const Q9X_ForkParam *fp)
{
    (void)state;(void)fp;
    int pid[2],fd[2];
    char data[2][1024];
    unsigned n[2]={0},done=0;
    for(unsigned i=0;i<2;i++) {
        fd[i]=q9_pty_shell(i,&pid[i]);
        if(fd[i]<0) q9_putu32(2,-fd[i]);
        CHECK(fd[i]>=0);
        CHECK(q9_open(i?"/pty1":"/pty0",3)==-Q9_ERR_DEVBSY);
        CHECK(q9_open(i?"/tty1":"/tty0",3)==-Q9_ERR_DEVBSY);
    }
    for(unsigned i=0;i<2;i++) {
        char cmd[]="echo SESSION0x\b\rexit\r";
        cmd[12]+=i;
        CHECK(q9_write(fd[i],cmd,sizeof cmd-1)==sizeof cmd-1);
    }
    for(unsigned tick=0;tick<150 && done<2;tick++) {
        for(unsigned i=0;i<2;i++) {
            if(fd[i]<0) continue;
            int count=q9_read(fd[i],data[i]+n[i],sizeof data[i]-n[i]-1);
            if(count==-Q9_ERR_EAGAIN) continue;
            if(count==-Q9_ERR_EOF) {
                q9_close(fd[i]);fd[i]=-1;done++;
            } else { CHECK(count>0);n[i]+=count; }
        }
        q9_sleep(2);
    }
    for(unsigned i=0;i<2;i++) {
        data[i][n[i]]=0;
        q9_puts(1,data[i]);
    }
    CHECK(done==2);
    for(unsigned i=0;i<2;i++) {
        uint32_t status=1;
        CHECK(q9_wait(&status)>0 && status==0);
    }
    /* Dropping a remote client closes the master while q9sh is
     * blocked for input. Ensure EOF retires it before the fallback kill. */
    int shell;
    int master=q9_pty_shell(0,&shell);
    CHECK(master>=0);
    q9_sleep(20);
    CHECK(!q9_close(master));
    q9_sleep(0x80000040U);
    CHECK(q9_send(shell,0)<0);
    uint32_t status=1;
    CHECK(q9_wait(&status)==shell && !status);
    q9_putln(1,"PTY verified");
    return 0;
}
