#include "../../../../../lib/q9rt/native/programs/user.h"
#include "../../../../../include/q9scf_options.h"
static int64_t get(unsigned int path, struct q9a_scf_path_options *p)
{ return call4(Q9A_I_GETSTT, path, Q9A_SS_PATHOPT, (uintptr_t)p, sizeof(*p)).value; }
static int64_t set(unsigned int path, const struct q9a_scf_path_options *p)
{ return call4(Q9A_I_SETSTT, path, Q9A_SS_PATHOPT, (uintptr_t)p, sizeof(*p)).value; }
static int same(const void *a, const void *b, size_t size)
{ const unsigned char *x=a,*y=b; for (size_t i=0;i<size;i++) if(x[i]!=y[i]) return 0; return 1; }
static void copy(void *a, const void *b, size_t size)
{ unsigned char *x=a; const unsigned char *y=b; while (size--) *x++=*y++; }
int q9a_program(const char *args)
{
    struct q9a_scf_path_options original, edit, result;
    if (equal(args,"directories-child")) {
        struct q9a_directories dirs;
        if(call(Q9A_DIRECTORIES,(uintptr_t)&dirs,0).value || !equal(dirs.data,"/dw0/subdir") || !equal(dirs.execution,"/dw0")) return 40;
        if(call(Q9A_I_CHDIR,(uintptr_t)"..",0).value || call(Q9A_I_CHDIR,(uintptr_t)"subdir",Q9A_MODE_EXEC).value) return 41;
        if(call(Q9A_DIRECTORIES,(uintptr_t)&dirs,0).value || !equal(dirs.data,"/dw0") || !equal(dirs.execution,"/dw0/subdir")) return 42;
        if(call(Q9A_I_OPEN,(uintptr_t)"inside.txt",1|Q9A_MODE_EXEC).value != 3 || call(Q9A_I_CLOSE,3,0).value) return 43;
        return 0;
    }
    if (equal(args,"directories")) {
        struct q9a_directories dirs;
        if(call(Q9A_I_CHDIR,0,0).value != -225 || call(Q9A_DIRECTORIES,0,0).value != -1) return 44;
        if(call(Q9A_I_CHDIR,(uintptr_t)"/dd/subdir",0).value) return 45;
        struct result child=fork_program("optcheck", "directories-child");
        if(child.value<0) return 46;
        struct result done=call(Q9A_WAIT,(uint64_t)child.value,0);
        if(done.value!=child.value || done.extra || call(Q9A_DIRECTORIES,(uintptr_t)&dirs,0).value ||
            !equal(dirs.data,"/dw0/subdir") || !equal(dirs.execution,"/dw0")) return 47;
        if(call(Q9A_I_CHDIR,(uintptr_t)"/dd/hello.txt",0).value >= 0 || call(Q9A_DIRECTORIES,(uintptr_t)&dirs,0).value ||
            !equal(dirs.data,"/dw0/subdir")) return 48;
        if(call(Q9A_I_CHDIR,(uintptr_t)"deep",0).value || call(Q9A_I_CHDIR,(uintptr_t)"...",0).value ||
            call(Q9A_DIRECTORIES,(uintptr_t)&dirs,0).value || !equal(dirs.data,"/dw0")) return 49;
        if(call(Q9A_I_CHDIR,(uintptr_t)"../../..",0).value || call(Q9A_DIRECTORIES,(uintptr_t)&dirs,0).value || !equal(dirs.data,"/dw0")) return 50;
        put("Data/exec directory inheritance, independence, rollback and traversal passed\r\n");return 0;
    }
    if ((equal(args, "line") || equal(args,"LINE"))) {
        char line[32];
        put("options line ready\r\n");
        if (call3(Q9A_I_READLN, 0, (uintptr_t)line, sizeof(line)).value != 6 ||
            !same(line, "MIXED\r", 6)) return 30;
        put("cooked noecho/upc passed\r\n"); return 0;
    }
    if (args[0]) {
        if (get(3, &edit) || edit.pd_echo || !edit.pd_case) return 20;
        edit.pd_case = 0;
        if (set(3, &edit) || call(Q9A_I_CLOSE, 3, 0).value) return 21;
        return 0;
    }
    if (get(0, &original) || call(Q9A_I_OPEN, (uintptr_t)"/term", 3).value != 3 ||
        call(Q9A_I_DUP, 3, 0).value != 4 || get(3,&edit)) return 1;
    edit.pd_echo=0; edit.pd_case=255; edit.pd_alf=0;
    if (set(3,&edit) || get(4,&result) || result.pd_echo || !result.pd_case || result.pd_alf) return 2;
    if (get(0,&result) || !same(&result,&original,sizeof(result))) return 3;
    if (call(Q9A_I_OPEN,(uintptr_t)"/term",3).value != 5 || get(5,&result) || !same(&result,&original,sizeof(result))) return 4;
    struct result child=fork_program("optcheck", "child");
    if(child.value<0) return 5;
    struct result done=call(Q9A_WAIT,(uint64_t)child.value,0);
    if(done.value!=child.value || done.extra || get(3,&result) || result.pd_case || result.pd_echo) return 6;
    if(call4(Q9A_I_GETSTT,3,0,0,sizeof(result)).value != -225 ||
       call4(Q9A_I_GETSTT,3,0,(uintptr_t)&result,sizeof(result)-1).value != -225 ||
       call4(Q9A_I_SETSTT,3,0,(uintptr_t)&result,sizeof(result)+1).value != -225 ||
       call4(Q9A_I_GETSTT,31,0,(uintptr_t)&result,sizeof(result)).value != -201 ||
       call(Q9A_I_GETSTT,3,99).value != -208) return 7;
    if(get(3,&original)) return 8;
    copy(&edit,&original,sizeof(edit)); edit.pd_echo=255; edit.pd_pause=255;
    if(set(3,&edit) != -225 || get(3,&result) || !same(&result,&original,sizeof(result))) return 9;
    copy(&edit,&original,sizeof(edit)); edit.pd_eorch=10;
    if(set(3,&edit) != -225) return 10;
    copy(&edit,&original,sizeof(edit)); edit.pd_inmap[0].string=1;
    if(set(3,&edit) != -225) return 11;
    if(call(Q9A_I_CLOSE,3,0).value || get(4,&result) || call(Q9A_I_CLOSE,4,0).value ||
       get(4,&result) != -201 || call(Q9A_I_CLOSE,5,0).value) return 12;
    put("SCF options: independent opens, inherited refs, dup, bounds and atomic rejection passed\r\n");
    return 0;
}
