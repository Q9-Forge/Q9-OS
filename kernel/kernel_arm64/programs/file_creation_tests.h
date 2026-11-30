/* Native create/mkdir attributes and initial-size checks over real RFM. */
static int file_creation_test(void)
{
    if (call4(Q9A_I_MAKDIR,(uintptr_t)"/dd/native-dir",2,0x157,0).value ||
        call4(Q9A_I_MAKDIR,(uintptr_t)"/dd/native-dir",2,0x777,0).value!=-218 ||
        call4(Q9A_I_MAKDIR,(uintptr_t)"/dd/no-parent/child",2,0x777,0).value!=-216 ||
        call4(Q9A_I_MAKDIR,(uintptr_t)"/term",2,0x777,0).value!=-203 ||
        call4(Q9A_I_MAKDIR,(uintptr_t)"/dd/bad-directory",Q9A_MODE_SIZE|2,0x777,32).value!=-203 ||
        call4(Q9A_I_MAKDIR,(uintptr_t)"exec-dir",2|Q9A_MODE_EXEC,0x777,0).value ||
        call4(Q9A_I_MAKDIR,(uintptr_t)"data-dir",2,0x777,0).value) return 240;
    struct result directory=call(Q9A_I_OPEN,(uintptr_t)"/dd/native-dir",1|Q9A_MODE_DIR);
    unsigned char descriptor[256];
    if (directory.value<0 || call4(Q9A_I_GETSTT,(uint64_t)directory.value,Q9A_SS_FD,(uintptr_t)descriptor,256).value ||
        !(descriptor[0]&0x80U) || call4(Q9A_I_GETSTT,(uint64_t)directory.value,Q9A_SS_FD,(uintptr_t)descriptor,257).value!=-225 ||
        call4(Q9A_I_GETSTT,(uint64_t)directory.value,Q9A_SS_FD,0,256).value!=-225 ||
        call(Q9A_I_CLOSE,(uint64_t)directory.value,0).value) return 241;
    if (call(Q9A_I_DELETE,(uintptr_t)"/dd/CMDS",Q9A_MODE_DIR).value!=-238) return 252;
    /* I$MakDir consumes no caller path, even when all 32 local paths are full. */
    for (unsigned int i=3;i<32;i++) if (call(Q9A_I_OPEN,(uintptr_t)"/term",2).value!=(int64_t)i) return 242;
    if (call4(Q9A_I_MAKDIR,(uintptr_t)"/dd/full-path-dir",2,0x777,0).value) return 243;
    for (unsigned int i=3;i<32;i++) if (call(Q9A_I_CLOSE,i,0).value) return 244;
    struct result file=call4(Q9A_I_CREATE,(uintptr_t)"/dd/sized-file",1|Q9A_MODE_SIZE,0x513,8193);
    unsigned char byte=0xff;
    if (file.value!=3 || call(Q9A_I_GETSTT,3,Q9A_SS_SIZE).value!=8193 ||
        call(Q9A_I_GETSTT,3,5).value || call3(Q9A_I_READ,3,(uintptr_t)&byte,1).value!=1 || byte ||
        call3(Q9A_I_WRITE,3,(uintptr_t)&byte,1).value!=-203 ||
        call3(Q9A_I_SETSTT,3,Q9A_SS_SIZE,10).value!=-203 || call(Q9A_I_CLOSE,3,0).value) return 245;
    if (call4(Q9A_I_CREATE,(uintptr_t)"/dd/invalid-permissions",2,0x888,0).value!=-203 ||
        call4(Q9A_I_CREATE,(uintptr_t)"/dd/wide-permissions",2,UINT64_MAX,0).value!=-225) return 246;
    file=call4(Q9A_I_CREATE,(uintptr_t)"/dd/size-ignored",3,0x113,1024);
    if (file.value!=3 || call(Q9A_I_GETSTT,3,Q9A_SS_SIZE).value || call(Q9A_I_CLOSE,3,0).value) return 247;
    file=call4(Q9A_I_CREATE,(uintptr_t)"/dd/change-size",3|Q9A_MODE_SIZE,0x113,10);
    if (file.value!=3 || call(Q9A_I_SEEK,3,8).value ||
        call3(Q9A_I_SETSTT,3,Q9A_SS_SIZE,3).value || call(Q9A_I_GETSTT,3,Q9A_SS_SIZE).value!=3 ||
        call(Q9A_I_GETSTT,3,5).value!=8 || call3(Q9A_I_SETSTT,3,Q9A_SS_SIZE,12).value ||
        call3(Q9A_I_SETSTT,3,Q9A_SS_ATTR,0x13).value || call(Q9A_I_CLOSE,3,0).value) return 248;
    if (call4(Q9A_I_CREATE,(uintptr_t)"/dd/change-size",3|Q9A_MODE_SIZE|Q9A_MODE_EXCL,0,99).value!=-218) return 249;
    file=call4(Q9A_I_CREATE,(uintptr_t)"/dd/change-size",2|Q9A_MODE_SIZE|Q9A_MODE_APPEND,0x13,5);
    if (file.value!=3 || call(Q9A_I_GETSTT,3,5).value!=5 ||
        call3(Q9A_I_WRITE,3,(uintptr_t)"end",3).value!=3 || call(Q9A_I_CLOSE,3,0).value) return 250;
    put("file creation PASS\r\n"); return 0;
}
