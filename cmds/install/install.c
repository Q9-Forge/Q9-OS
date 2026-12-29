/* The installer runs from recovery RAM. Only files named by the build's
 * immutable package are managed. Configuration and credentials are local. */
#include "q9help.h"
#include "q9rt.h"
#include "q9io_abi.h"
#include "q9errno.h"
#include "q9expand.h"
#include "q9_install.h"
#include "install_stub.h"
#include "q9boot_devices.h"
#include "../../driver/block/common/gpt.h"

#define ROOT Q9_SATA_VOLUME
#if INSTALL_LOADER_ONLY
#define JOURNAL ROOT "/q9hdundo.bin"
#define FINALIZING ROOT "/q9hddone.bin"
#define OLD_SUFFIX ".q9hdold"
#define NEW_SUFFIX ".q9hdnew"
#else
#define JOURNAL ROOT "/q9undo.bin"
#define FINALIZING ROOT "/q9done.bin"
#define OLD_SUFFIX ".q9old"
#define NEW_SUFFIX ".q9new"
#endif
#define PACKAGE Q9_RECOVERY_VOLUME "/SYS/system.pak"
#define MAX_FILE 2097152U
#define say(s) q9_puts(1,s)
#define CHECK(x) do { if (!(x)) return -1; } while(0)

struct entry {
    char name[104];
    unsigned size,packed,crc;
    uint8_t *src;
};
enum { KEEP, ADD, REPLACE };
struct previous { unsigned action, size, crc; };
struct journal {
    uint32_t package;
    struct q9_volume_id volume;
    uint8_t original[512];
    struct previous files[PACKAGE_COUNT];
    uint32_t sum;
};
struct job {
    uint8_t packed[1900000],data[MAX_FILE];
    struct entry files[PACKAGE_COUNT];
    struct journal undo;
    struct q9_boot_switch change;
    struct q9_slice slice;
    const char *at;
    int volume;
};
static unsigned crc(const void *p,unsigned n) { return ~gpt_crc(~0U,p,n); }
static int equal(const void *x,const void *y,unsigned n)
{
    const uint8_t *a=x,*b=y;
    while(n--) if(*a++!=*b++) return 0;
    return 1;
}
static void cat(char *out,const char *a,const char *b)
{
    while(*a) *out++=*a++;
    while((*out++=*b++)) {}
}

/* 1 = present, 0 = missing. Fail closed on access and transport errors. */
static int readfile(const char *path,void *dst,unsigned limit,unsigned *size)
{
    int fd=q9_open(path,Q9_READ);
    if(fd<0) return fd==-Q9_ERR_PNNF?0:-1;
    unsigned pos=0;
    int err=q9_getstat(fd,Q9A_SS_SIZE,size);
    while(!err && *size<=limit && pos<*size) {
        unsigned n=*size-pos;
        int got=q9_read(fd,(uint8_t *)dst+pos,n>4096?4096:n);
        if(got<=0) {err=1;break;}
        pos+=got;
    }
    return q9_close(fd)<0 || err || pos!=*size ? -1:1;
}
static int matches(struct job *j,const char *name,unsigned size,unsigned sum)
{
    unsigned n;
    return readfile(name,j->data,MAX_FILE,&n)==1 && size==n && crc(j->data,n)==sum;
}
static int create(struct job *j,const char *name,const uint8_t *data,unsigned size)
{
    unsigned sum=crc(data,size);
    int fd=q9_create(name,Q9_WRITE|Q9A_MODE_EXCL,0x3f);
    CHECK(fd>=0);
    unsigned pos=0;
    while(pos<size) {
        unsigned n=size-pos;
        int done=q9_write(fd,data+pos,n>4096?4096:n);
        if(done<=0) break;
        pos+=done;
    }
    CHECK(!q9_close(fd) && pos==size && matches(j,name,size,sum));
    return 0;
}
static int exists(const char *path)
{
    int fd=q9_open(path,Q9_READ);
    if(fd<0) return fd==-Q9_ERR_PNNF?0:-1;
    return q9_close(fd)<0?-1:1;
}
static int parents(char *path)
{
    for(char *s=path+sizeof(ROOT);*s;s++) if(*s=='/') {
        *s=0;
        int fd=q9_open(path,Q9_READ|Q9_DIR);
        int err=fd>=0?q9_close(fd):fd==-Q9_ERR_PNNF?q9_makdir(path,Q9_WRITE,0x3f):-1;
        *s='/';
        CHECK(!err);
    }
    return 0;
}
static int move(const char *from,const char *to)
{
    unsigned leaf=0;
    for(unsigned i=0;from[i];i++) if(from[i]=='/') leaf=i+1;
    char dir[104];
    CHECK(leaf && leaf<sizeof(dir) && equal(from,to,leaf));
    memcpy(dir,from,leaf-1);
    dir[leaf-1]=0;
    struct q9a_rename r={0};
    CHECK(q9_strlen(from+leaf)<64 && q9_strlen(to+leaf)<64);
    cat(r.old_name,from+leaf,"");
    cat(r.new_name,to+leaf,"");
    int fd=q9_open(dir,Q9_READ|Q9_DIR);
    CHECK(fd>=0);
    int err=q9_setstat(fd,Q9A_SS_RENAME,&r);
    return q9_close(fd)<0 || err?-1:0;
}
static int unpack(struct job *j,const struct entry *e)
{
    if(e->packed==e->size) memcpy(j->data,e->src,e->size);
    else CHECK(!q9_expand(e->src,j->data,e->packed,e->size));
    CHECK(crc(j->data,e->size)==e->crc);
    return 0;
}
static int inventory(struct job *j)
{
    unsigned left;
    CHECK(readfile(PACKAGE,j->packed,sizeof(j->packed),&left)==1 && crc(j->packed,left)==PACKAGE_CRC);
    uint8_t *p=j->packed;
    for(unsigned i=0;i<PACKAGE_COUNT;i++) {
        struct entry *e=j->files+i;
        CHECK(left>=100 && p[0] && p[0]!='/' && !p[87]);
        unsigned n=0;
        for(unsigned k=0;p[k];k++) {
            unsigned c=p[k];
            CHECK((c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') ||
                  c=='_' || c=='-' || (c=='.' && n) || (c=='/' && n));
            n=c=='/'?0:n+1;
            CHECK(n<=53);
        }
        CHECK(n);
        cat(e->name,ROOT "/",(char *)p);
        e->size=q9_getle32(p,88);e->packed=q9_getle32(p,92);e->crc=q9_getle32(p,96);
        CHECK(e->size<=MAX_FILE && e->packed && e->packed<=e->size && e->packed<=left-100);
        e->src=p+100;
        CHECK(!unpack(j,e));
        p+=100+e->packed;
        left-=100+e->packed;
    }
    return left?-1:0;
}

#include "pc.h"

/* startup is local configuration once installed: it may differ from the package. */
static int is_startup(const char *name)
{
    return q9_strieq(name,INSTALL_ROOT "/startup");
}

static int record(struct job *j,int fresh)
{
    struct journal *u=&j->undo;
    j->at=JOURNAL;
    CHECK(exists(JOURNAL)==0 && exists(FINALIZING)==0);
    u->package=PACKAGE_CRC;
    u->volume=j->change.id;
    memcpy(u->original,j->change.before,512);
    for(unsigned i=0;i<PACKAGE_COUNT;i++) {
        struct entry *e=j->files+i;
        struct previous *p=u->files+i;
        j->at=e->name;
        CHECK(!parents(e->name));
        char sibling[112];
        cat(sibling,e->name,OLD_SUFFIX);CHECK(!exists(sibling));
        cat(sibling,e->name,NEW_SUFFIX);CHECK(!exists(sibling));
        int found=readfile(e->name,j->data,MAX_FILE,&p->size);
        CHECK(found>=0 && !(fresh && found));
        if(!found) p->action=ADD;
        else {
            p->crc=crc(j->data,p->size);
            p->action=(p->size==e->size && p->crc==e->crc) ||
                is_startup(e->name) ? KEEP:REPLACE;
        }
    }
    u->sum=crc(u,sizeof(*u)-4);
    j->at=JOURNAL;
    return create(j,JOURNAL,(uint8_t *)u,sizeof(*u));
}
static int read_record(struct job *j,const char *record_path)
{
    unsigned n;
    struct journal *u=&j->undo;
    j->at=record_path;
    CHECK(readfile(record_path,u,sizeof(*u),&n)==1 && n==sizeof(*u) &&
          u->package==PACKAGE_CRC && u->sum==crc(u,sizeof(*u)-4) &&
          equal(&u->volume,&j->change.id,16) && equal(u->original+440,j->change.before+440,72));
    return 0;
}

static int stage(struct job *j)
{
    for(unsigned i=0;i<PACKAGE_COUNT;i++) {
        struct entry *e=j->files+i;
        if(j->undo.files[i].action==KEEP) continue;
        char temp[112];
        j->at=e->name;
        cat(temp,e->name,NEW_SUFFIX);
        CHECK(!unpack(j,e) && !create(j,temp,j->data,e->size));
    }
    say("Staged and verified.\r");
    return 0;
}

static int publish(struct job *j)
{
    for(unsigned i=0;i<PACKAGE_COUNT;i++) {
        struct entry *e=j->files+i;
        struct previous *p=j->undo.files+i;
        if(p->action==KEEP) continue;
        char temp[112],old[112];
        j->at=e->name;
        cat(temp,e->name,NEW_SUFFIX);
        cat(old,e->name,OLD_SUFFIX);
        CHECK(matches(j,temp,e->size,e->crc));
        if(p->action==REPLACE) {
            CHECK(matches(j,e->name,p->size,p->crc) && !move(e->name,old));
        }
        CHECK(!move(temp,e->name));
    }
    return 0;
}

static int verify(struct job *j)
{
    for(unsigned i=0;i<PACKAGE_COUNT;i++) {
        struct entry *e=j->files+i;
        j->at=e->name;
        if(is_startup(e->name)) CHECK(exists(e->name)==1);
        else CHECK(matches(j,e->name,e->size,e->crc));
    }
    return 0;
}

/* Check every managed file before rollback changes anything, so that a file
 * that cannot be restored stops it while the disk is still unchanged. */
static int undo_ready(struct job *j)
{
    for(unsigned i=0;i<PACKAGE_COUNT;i++) {
        struct previous *p=j->undo.files+i;
        if(p->action==KEEP) continue;
        struct entry *e=j->files+i;
        char old[112];
        j->at=e->name;
        cat(old,e->name,OLD_SUFFIX);
        int backup=exists(old),active=exists(e->name);
        CHECK(backup>=0 && active>=0);
        if(backup) CHECK(p->action==REPLACE && matches(j,old,p->size,p->crc));
        if(active && (backup || p->action==ADD) && !is_startup(e->name))
            CHECK(matches(j,e->name,e->size,e->crc));
    }
    return 0;
}

static int finish(struct job *j,int rollback)
{
    int closing=exists(FINALIZING);
    CHECK(closing>=0 && !(rollback && closing));
    CHECK(!read_record(j,closing?FINALIZING:JOURNAL));
    if(!rollback) {
        CHECK(!verify(j) && !plan(j) && equal(j->change.before,j->change.code,440));
        /* Commit before retiring backups. Interrupted cleanup may only resume. */
        if(!closing) CHECK(!move(JOURNAL,FINALIZING));
    } else {
        CHECK(!undo_ready(j));
        if(!equal(j->undo.original,j->change.before,512)) {
            CHECK(!plan(j) && equal(j->change.before,j->change.code,440));
            memcpy(j->change.code,j->undo.original,440);
            CHECK(!activate(j));
        }
    }
    for(unsigned i=PACKAGE_COUNT;i--;) {
        struct previous *p=j->undo.files+i;
        if(p->action==KEEP) continue;
        struct entry *e=j->files+i;
        j->at=e->name;
        char old[112],temp[112];
        cat(old,e->name,OLD_SUFFIX);
        cat(temp,e->name,NEW_SUFFIX);
        int backup=exists(old),active=exists(e->name);
        CHECK(backup>=0 && active>=0);
        if(backup) CHECK(p->action==REPLACE && matches(j,old,p->size,p->crc));
        if(rollback) {
            if(active && (backup || p->action==ADD)) {
                CHECK((is_startup(e->name) || matches(j,e->name,e->size,e->crc)) &&
                      !q9_delete(e->name,Q9_WRITE));
            }
            if(backup) CHECK(!move(old,e->name));
            if(p->action==REPLACE) CHECK(matches(j,e->name,p->size,p->crc));
            if(exists(temp)) CHECK(!q9_delete(temp,Q9_WRITE));
        } else if(backup) CHECK(!q9_delete(old,Q9_WRITE));
    }
    CHECK(!q9_delete(rollback?JOURNAL:FINALIZING,Q9_WRITE));
    say(rollback?"Rollback verified.\r":"Installation finalized.\r");
    return 0;
}

static int answer(const char *prompt,const char *expected)
{
    char line[32];
    say(prompt);
    int n=q9_readln(0,line,sizeof(line)-1);
    if(n<=0 || (line[n-1]!='\r' && line[n-1]!='\n')) return 0;
    line[n-1]=0;
    return q9_strieq(line,expected);
}

static int run_install(struct job *j,const char *cmd,char *id)
{
    char guid[37];
    int status_only=q9_strieq(cmd,"status");
    if(!*cmd || status_only) {
        int pid=q9_fork_load("diskinfo","",1,3);
        uint32_t status;
        if(pid>0) (void)q9_wait(&status);
    }
    j->at="disk, GPT or existing boot code";
    CHECK(!discover(j,guid));
    say("Eligible target 1   /hd0   Q9 " TARGET "   " INSTALL_ROOT "   ");
    q9_putu32(1,(uint32_t)(j->slice.count>>11));say(" MiB\r");
    say("Partition ID ");say(guid);say("\r");
    int installed=exists(INSTALL_ROOT "/q9boot")==1;
    say(installed?"Existing Q9 bootfile. Use upgrade to update this system.\r":"No installed bootfile.\r");
    if(exists(FINALIZING)==1) say("Finish cleanup with install finalize.\r");
    if(exists(JOURNAL)==1) say("Rollback record present. Use the same installation medium.\r");
#if INSTALL_LOADER_ONLY
    int other_transaction=exists(ROOT "/q9done.bin");
    if(exists(ROOT "/q9undo.bin")==1) say("Prior system rollback record retained.\r");
    if(other_transaction==1) say("Finish the prior system install cleanup first.\r");
#else
    int other_transaction=exists(ROOT "/q9hdundo.bin");
    if(!other_transaction) other_transaction=exists(ROOT "/q9hddone.bin");
    if(other_transaction==1) say("Resolve the 1080p loader transaction with its installer first.\r");
#endif
    if(status_only) return 0;
    j->at="another installation transaction";
    CHECK(other_transaction==0);
    if(!*cmd) {
        say("Choose an operation or press Return to cancel.\r");
        char choice[8];
#if INSTALL_LOADER_ONLY
        say("2 Upgrade loader   4 Verify   5 Rollback   6 Finalize\rChoice? ");
#else
        if(!installed) say("1 Fresh   ");
        say("2 Upgrade   3 Repair   4 Verify   5 Rollback   6 Finalize\rChoice? ");
#endif
        int n=q9_readln(0,choice,sizeof(choice));
        if(n!=2 || (choice[1]!='\r' && choice[1]!='\n')) goto cancel;
        switch(choice[0]) {
        case '1': cmd="fresh"; break;
        case '2': cmd="upgrade"; break;
        case '3': cmd="repair"; break;
        case '4': cmd="verify"; break;
        case '5': cmd="rollback"; break;
        case '6': cmd="finalize"; break;
        default: goto cancel;
        }
    }
    if(installed && q9_strieq(cmd,"fresh")) {
        say("Fresh unavailable. Use install upgrade. No changes made.\r");
        return 1;
    }
    j->at="partition ID";
    if(*id) {
        CHECK(q9_strieq(id,guid));
    } else {
        if(!answer("Select eligible target [1] or Return to cancel? ","1")) goto cancel;
        say(cmd);say(" Q9 " TARGET " on /hd0 " INSTALL_ROOT "\r");
        if(!q9_strieq(cmd,"verify")) {
            if(q9_strieq(cmd,"finalize")) say("Deletes rollback backups permanently.\r");
            else if(q9_strieq(cmd,"rollback")) say("Restores saved files and boot code.\r");
            else if(q9_strieq(cmd,"fresh") || q9_strieq(cmd,"repair") || q9_strieq(cmd,"upgrade"))
                say("Writes system files and switches legacy BIOS boot.\r");
            else goto cancel;
            if(!answer("Type YES to proceed or Return to cancel? ","YES")) goto cancel;
        }
        char current[37];
        j->at="target recheck";
        CHECK(!discover(j,current) && q9_strieq(current,guid));
    }
    /* Pin the mount across file operations, including FAT cache flushes.
     * The switch still requires this to be the only outstanding path. */
    j->volume=q9_open(ROOT "@",q9_strieq(cmd,"verify")?Q9_READ:Q9_WRITE);
    CHECK(j->volume>=0);
    j->at=PACKAGE;
    CHECK(!inventory(j));
    if(q9_strieq(cmd,"rollback")) return finish(j,1);
    if(q9_strieq(cmd,"finalize")) return finish(j,0);
    if(q9_strieq(cmd,"verify")) {
        CHECK(!verify(j));
        j->at="BIOS map";
        CHECK(!plan(j) && equal(j->change.before,j->change.code,440));
        say("Installation verified.\r");
        return 0;
    }
    int fresh=q9_strieq(cmd,"fresh");
    j->at="operation or existing installation";
#if INSTALL_LOADER_ONLY
    CHECK(q9_strieq(cmd,"upgrade"));
#else
    CHECK(fresh || q9_strieq(cmd,"repair") || q9_strieq(cmd,"upgrade"));
#endif
    if(!fresh) {
        CHECK(matches(j,INSTALL_ROOT "/SYS/q9ready",8,crc("Q9ROOT1\r",8)));
        if(q9_strieq(cmd,"upgrade")) CHECK(exists(INSTALL_ROOT "/q9boot")==1);
    }
    say("Checking destination.\r");
    CHECK(!record(j,fresh));
    say("Rollback record verified. Staging files.\r");
    CHECK(!stage(j) && !publish(j) && !verify(j));
    j->at="BIOS map";
    CHECK(!plan(j));
    j->at="BIOS switch";
    CHECK(!activate(j));
    say("Installation verified. Retain this USB for rollback or finalize.\r");
    return 0;
cancel:
    say("Cancelled. No changes made.\r");
    return 0;
}

int32_t q9_main(void *state,const Q9X_ForkParam *fp)
{
    if (fp && q9_help_requested(fp->params, fp->param_size)) {
        q9_putln(1, "Usage: install status|fresh|upgrade|repair|verify|rollback|finalize [ID]");
        return 0;
    }
    if(!fp || fp->owner || fp->mem_size<sizeof(struct job)) return 203;
    struct job *j=state;
    char args[64];
    unsigned n=0;
    while(n<fp->param_size && fp->params[n] && fp->params[n]!='\r' && fp->params[n]!='\n') {
        if(n>=sizeof(args)-1) return 225;
        args[n]=fp->params[n];++n;
    }
    args[n]=0;
    char *cmd=args;
    while(*cmd==' ') ++cmd;
    char *id=cmd;
    while(*id && *id!=' ') ++id;
    while(*id==' ') *id++=0;
    j->volume=-1;
    int result=run_install(j,cmd,id);
    if(j->volume>=0 && q9_close(j->volume)<0) result=-1;
    if(result) {
        say("Stopped at ");say(j->at);say(". Check install status before reboot.\r");
        return 1;
    }
    return 0;
}
