/* First-run console preferences. Never interpret a settings file as a script. */
#define SETUP_FILE "/dd/SYS/setup.cfg"
#define SETUP_DEFAULT "Q9S100+0000\r"
#define SETUP_SIZE 12

static int setup_valid(char *p)
{
    int i;
    if (p[0]!='Q' || p[1]!='9' || p[2]!='S' || p[3]!='1' ||
        (p[4]!='0' && p[4]!='1') || (p[5]!='0' && p[5]!='1') ||
        (p[6]!='+' && p[6]!='-') || p[11]!='\r') return 0;
    for (i=7; i<=10; ++i)
        if (p[i]<'0' || p[i]>'9') return 0;
    int minutes = ((p[7]-'0')*10 + p[8]-'0')*60 + (p[9]-'0')*10 + p[10]-'0';
    return p[9]<'6' && minutes <= (p[6]=='-' ? 720 : 840);
}

static int setup_read(char *p)
{
    int fd = q9_open(SETUP_FILE, Q9_READ);
    if (fd < 0) return 0;
    long n = q9_read(fd, p, SETUP_SIZE+1);
    q9_close(fd);
    p[SETUP_SIZE]=0;
    return n == SETUP_SIZE && setup_valid(p);
}

static void setup_apply(Q9SH_State *st, char *p, int force)
{
    char offset[6];
    copy(offset,p+6,sizeof offset);
    if (force || !env_get(st,"TZOFFSET")) env_set(st,"TZOFFSET",offset);
    st->path_prompt = p[4]=='1';
    if (force) env_unset(st,"PROMPT");
    st->del_forward = p[5]=='1';
}

static void setup_line(char *text)
{
    put(PATH_STDOUT,text);
    put_cr(PATH_STDOUT);
}

static int setup_present(char *path)
{
    int fd = q9_open(path,Q9_READ);
    if (fd < 0) return 0;
    q9_close(fd);
    return 1;
}

static int setup_command(Q9SH_State *st, char *args)
{
    char data[SETUP_SIZE+1], check[SETUP_SIZE+1];
    char *a = args;
    int saved = setup_read(data);
    if (!saved) copy(data,SETUP_DEFAULT,sizeof data);
    if (!*a) {
        setup_line("Q9 setup");
        setup_line(saved ? "Saved preferences found." : "No saved preferences.");
        setup_line("setup path     Show the directory in the prompt");
        setup_line("setup simple   Use the standard prompt");
        setup_line("setup delete   DEL deletes forward, BS deletes backward");
        setup_line("setup erase    Both keys delete backward");
        setup_line("setup +0530    Set TZOFFSET (+HHMM or -HHMM). Clock stays UTC.");
        setup_line("setup save     Save once on /dd (temporary on RAM disks)");
        setup_line("setup reset    Remove saved preferences and restore defaults");
        setup_line(setup_present("/dd/CMDS/wifijoin") ?
            "Wi-Fi tool installed. Use wifijoin with board firmware." :
            "No wifijoin command on /dd.");
        setup_line(setup_present("/dd/CMDS/q9ssh") ?
            "SSH server installed. Keys required. Setup leaves access unchanged." :
            "No SSH server on /dd.");
        return 0;
    }
    if (same_ieq(a,"reset")) {
        if (setup_present(SETUP_FILE) && (!saved || q9_delete(SETUP_FILE,Q9_WRITE)<0)) {
            setup_line("Cannot remove settings. Check " SETUP_FILE);
            return 1;
        }
        copy(data,SETUP_DEFAULT,sizeof data);
    } else {
        char *v;
        data[4] = st->path_prompt ? '1' : '0';
        data[5] = st->del_forward ? '1' : '0';
        v = env_get(st,"TZOFFSET");
        if (v && len(v)==5) copy(data+6,v,6);
        if (same_ieq(a,"path")) data[4]='1';
        else if (same_ieq(a,"simple")) data[4]='0';
        else if (same_ieq(a,"delete")) data[5]='1';
        else if (same_ieq(a,"erase")) data[5]='0';
        else if (len(a)==5 && (*a=='+' || *a=='-')) copy(data+6,a,6);
        else if (!same_ieq(a,"save")) {
            setup_line("Type setup for options.");
            return 1;
        }
        data[11]='\r';
        if (!setup_valid(data)) {
            setup_line("Invalid UTC offset.");
            return 1;
        }
        if (same_ieq(a,"save")) {
            if (saved || setup_present(SETUP_FILE)) {
                setup_line("Settings already exist. Use setup reset before changing them.");
                return 1;
            }
            int fd = q9_create(SETUP_FILE,Q9_WRITE,Q9SH_FILE_ATTR);
            if (fd < 0) {
                setup_line("Cannot create " SETUP_FILE ". Check /dd/SYS is writable.");
                return 1;
            }
            long n = q9_write(fd,data,SETUP_SIZE);
            int closed = q9_close(fd);
            if (n!=SETUP_SIZE || closed<0 || !setup_read(check) || !same(data,check)) {
                setup_line("Settings verification failed. Check " SETUP_FILE);
                return 1;
            }
            setup_line("Verified " SETUP_FILE);
        }
    }
    setup_apply(st,data,1);
    return 0;
}
