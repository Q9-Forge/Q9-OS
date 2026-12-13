#include "../../../../../lib/q9rt/native/programs/user.h"
static int64_t rfm(uint64_t op, uint64_t path, void *p, uint64_t n)
{
    if (op == Q9A_I_OPEN) return call(Q9A_I_OPEN, (uintptr_t)p, 1).value;
    if (op == Q9A_I_READ) return call3(Q9A_I_READ, path, (uintptr_t)p, n).value;
    if (op == Q9A_I_CLOSE) return call(Q9A_I_CLOSE, path, 0).value;
    return call(0xffff, 0, 0).value;
}
static int bulk_io(unsigned char bytes[4096])
{
    static const unsigned int sizes[]={1,511,512,513,4095,4096};
    uint64_t began=(uint64_t)call(Q9A_TICKS,0,0).value;
    int64_t path=call(Q9A_I_CREATE,(uintptr_t)"/dd/bulk-check",2).value;
    if(path<0) return 39;
    unsigned int total=0;
    for(unsigned int block=0;block<70;block++) {
        unsigned int count=block<6?sizes[block]:4096;
        for(unsigned int i=0;i<count;i++) bytes[i]=(unsigned char)((total+i)*37+11);
        if(call3(Q9A_I_WRITE,(uint64_t)path,(uintptr_t)bytes,count).value!=count) {
            put("bulk write failed size ");number(count);put("\r\n");return 40;
        }
        total+=count;
    }
    if(call(Q9A_I_CLOSE,(uint64_t)path,0).value) return 41;
    path=call(Q9A_I_OPEN,(uintptr_t)"/dd/bulk-check",1).value;
    if(path<0) return 42;
    unsigned int offset=0;
    while(offset<total) {
        int64_t count=call3(Q9A_I_READ,(uint64_t)path,(uintptr_t)bytes,4096).value;
        if(count<=0 || (uint64_t)count>total-offset) return 43;
        for(unsigned int i=0;i<(unsigned int)count;i++) if(bytes[i]!=(unsigned char)((offset+i)*37+11)) return 44;
        offset+=(unsigned int)count;
    }
    if(call3(Q9A_I_READ,(uint64_t)path,(uintptr_t)bytes,1).value!=-211 || call(Q9A_I_CLOSE,(uint64_t)path,0).value) return 45;
    put("RFM bulk PASS bytes ");number(total);put(" ticks ");
    number((uint64_t)call(Q9A_TICKS,0,0).value-began);put("\r\n");return 0;
}
int q9a_program(const char *args)
{
    unsigned char bytes[4096];
    if(equal(args,"bulk")) return bulk_io(bytes);
    if(equal(args,"async-a") || equal(args,"async-b")) {
        int a=equal(args,"async-a");
        put(a?"async start A\r\n":"async start B\r\n");
        int64_t path=call(Q9A_I_CREATE,(uintptr_t)(a?"/dd/async-a":"/dd/async-b"),2).value;
        if(path<0) { put(a?"async failed A\r\n":"async failed B\r\n");return 46; }
        for(unsigned int i=0;i<4096;i++) bytes[i]=(unsigned char)(a?'A':'B');
        if(call3(Q9A_I_WRITE,(uint64_t)path,(uintptr_t)bytes,4096).value!=4096 || call(Q9A_I_CLOSE,(uint64_t)path,0).value) return 47;
        put(a?"async done A\r\n":"async done B\r\n");return 0;
    }
    if (equal(args, "open-child")) {
        if (call(Q9A_I_OPEN, (uintptr_t)"/dd/binary", 1).value != -253 ||
            call(Q9A_I_CLOSE, 3, 0).value || call(Q9A_I_CLOSE, 4, 0).value) return 28;
        return 0;
    }
    if (args[0]) {
        uint64_t path = decimal(args);
        /* Inherited descriptor shares the cursor, but closing it is local. */
        if (rfm(Q9A_I_READ, path, bytes, 1) != 1 || bytes[0] != 0 || rfm(Q9A_I_CLOSE, path, 0, 0)) return 20;
        return 0;
    }
    if (call(Q9A_I_OPEN, 0, 1).value != -225 ||
        call(Q9A_I_CLOSE, UINT64_MAX, 0).value != -201 ||
        call(Q9A_I_SEEK, 0, 0).value != -208 ||
        call3(Q9A_I_WRITE, 0, (uintptr_t)bytes, 1).value != -203) return 1;
    if (call(Q9A_I_OPEN, (uintptr_t)"/DD/missing", 1).value != -216) return 14;
    struct q9a_fd_info info; info.id=1;
    if (call4(Q9A_I_GETSTT,0,Q9A_SS_FDINFO,(uintptr_t)&info,sizeof(info)).value != -208 ||
        call4(Q9A_I_GETSTT,0,Q9A_SS_FDINFO,0,sizeof(info)).value != -225 ||
        call4(Q9A_I_GETSTT,0,Q9A_SS_FDINFO,(uintptr_t)&info,sizeof(info)-1).value != -225) return 15;
    int64_t path = rfm(Q9A_I_OPEN, 0, (void *)"/DD/binary", 0);
    if (path != 3) return 2;
    if (rfm(Q9A_I_READ, 3, bytes, 4097) != -225 || rfm(Q9A_I_READ, 3, 0, 1) != -225 ||
        rfm(Q9A_I_READ, 3, bytes, 0) != 0) return 3;
    struct result child = fork_program("rfmcheck", "3");
    if (child.value < 0) return 4;
    struct result done = call(Q9A_WAIT, (uint64_t)child.value, 0);
    if (done.value != child.value || done.extra) return 5;
    if (call(Q9A_I_GETSTT, 3, 5).value != 1 || call(Q9A_I_GETSTT, 3, 2).value != 8448 ||
        call(Q9A_I_SEEK, 3, 0).value) return 11;
    if (call(Q9A_I_GETSTT, 3, 0xff).value != -208 ||
        call3(Q9A_I_WRITE, 3, (uintptr_t)bytes, 1).value != -203) return 13;
    int64_t duplicate = call(Q9A_I_DUP, 3, 0).value;
    if (duplicate != 4 || call(Q9A_I_CLOSE, 3, 0).value || call(Q9A_I_DUP, 4, 0).value != 3 || call(Q9A_I_CLOSE, 4, 0).value) return 12;
    unsigned int total = 0;
    for (;;) {
        int64_t n = rfm(Q9A_I_READ, 3, bytes, sizeof(bytes));
        if (n == -211) break;
        if (n <= 0) return 6;
        for (int64_t i = 0; i < n; i++) if (bytes[i] != (unsigned char)(total + (unsigned int)i)) return 7;
        total += (unsigned int)n;
    }
    if (total != 8448 || rfm(Q9A_I_CLOSE, 3, 0, 0) || rfm(Q9A_I_CLOSE, 3, 0, 0) != -201) return 8;
    if (call(Q9A_I_OPEN, (uintptr_t)"/dd/empty", 1).value != 3 ||
        rfm(Q9A_I_READ, 3, bytes, 1) != -211 ||
        rfm(Q9A_I_READ, 3, bytes, 0) != 0 || rfm(Q9A_I_CLOSE, 3, 0, 0)) return 21;
    int64_t created = call(Q9A_I_CREATE, (uintptr_t)"/dd/create-check", 2).value;
    if (created != 3 || call3(Q9A_I_WRITE, 3, (uintptr_t)"long contents", 13).value != 13 ||
        rfm(Q9A_I_CLOSE, 3, 0, 0)) return 22;
    if (call(Q9A_I_CREATE, (uintptr_t)"/dd/create-check", 2 | Q9A_MODE_EXCL).value != -218) return 23;
    if (call(Q9A_I_CREATE, (uintptr_t)"/dd/create-check", 2).value != 3 ||
        call(Q9A_I_GETSTT, 3, 2).value != 0 ||
        call3(Q9A_I_WRITE, 3, (uintptr_t)"A", 1).value != 1 || rfm(Q9A_I_CLOSE, 3, 0, 0)) return 24;
    if (call(Q9A_I_CREATE, (uintptr_t)"/dd/create-check", 2 | Q9A_MODE_APPEND).value != 3 ||
        call(Q9A_I_GETSTT, 3, 5).value != 1 ||
        call3(Q9A_I_WRITE, 3, (uintptr_t)"B", 1).value != 1 || rfm(Q9A_I_CLOSE, 3, 0, 0)) return 25;
    if (rfm(Q9A_I_OPEN, 0, (void *)"/dd/create-check", 0) != 3 ||
        rfm(Q9A_I_READ, 3, bytes, sizeof(bytes)) != 2 || bytes[0] != 'A' || bytes[1] != 'B' ||
        rfm(Q9A_I_READ, 3, bytes, 1) != -211 || rfm(Q9A_I_CLOSE, 3, 0, 0)) return 26;
    if (call(Q9A_I_DELETE, (uintptr_t)"/dd/create-check", 0).value ||
        call(Q9A_I_CREATE, (uintptr_t)"/dd/create-check", 2 | Q9A_MODE_EXCL).value != 3 ||
        rfm(Q9A_I_CLOSE, 3, 0, 0) || call(Q9A_I_DELETE, (uintptr_t)"/dd/create-check", 0).value) return 27;
    if (call(Q9A_I_OPEN, (uintptr_t)"/dd/binary", 0).value != 3 ||
        call(Q9A_I_GETSTT, 3, 2).value != 8448 ||
        call3(Q9A_I_READ, 3, (uintptr_t)bytes, 1).value != -203 ||
        call3(Q9A_I_WRITE, 3, (uintptr_t)bytes, 1).value != -203 ||
        call(Q9A_I_DUP, 3, 0).value != 4 || call(Q9A_I_CLOSE, 3, 0).value ||
        call(Q9A_I_GETSTT, 4, 2).value != 8448 || call(Q9A_I_CLOSE, 4, 0).value) return 29;
    if (call(Q9A_I_OPEN, (uintptr_t)"/dd/binary", 1 | Q9A_MODE_SHARE).value != 3 ||
        call(Q9A_I_DUP, 3, 0).value != 4) return 30;
    struct result opener = fork_program("rfmcheck", "open-child");
    if (opener.value < 0) return 31;
    struct result opened = call(Q9A_WAIT, (uint64_t)opener.value, 0);
    if (opened.value != opener.value || opened.extra || call(Q9A_I_CLOSE, 3, 0).value ||
        call(Q9A_I_OPEN, (uintptr_t)"/dd/binary", 1).value != -253 ||
        call(Q9A_I_CLOSE, 4, 0).value || call(Q9A_I_OPEN, (uintptr_t)"/dd/binary", 1).value != 3 ||
        call(Q9A_I_OPEN, (uintptr_t)"/dd/binary", 1 | Q9A_MODE_SHARE).value != -253 ||
        call(Q9A_I_CLOSE, 3, 0).value) return 32;
    if (call(Q9A_I_OPEN, (uintptr_t)"/dd/hello.txt", 1 | Q9A_MODE_EXEC).value != -214 ||
        call(Q9A_I_OPEN, (uintptr_t)"/dd/execute.txt", 4).value != 3 ||
        call3(Q9A_I_READ, 3, (uintptr_t)bytes, 1).value != 1 || bytes[0] != 'X' ||
        call3(Q9A_I_WRITE, 3, (uintptr_t)bytes, 1).value != -203 || call(Q9A_I_CLOSE, 3, 0).value) return 33;
    if (call(Q9A_I_OPEN, (uintptr_t)"/term", 0).value != 3 ||
        call3(Q9A_I_READ, 3, (uintptr_t)bytes, 1).value != -203 ||
        call3(Q9A_I_WRITE, 3, (uintptr_t)bytes, 1).value != -203 || call(Q9A_I_CLOSE, 3, 0).value) return 34;
    /* Fill the path table, leave every path open; exit must release all of them. */
    for (unsigned int i = 0; i < 29; i++) if (rfm(Q9A_I_OPEN, 0, (void *)"/DD/empty", 0) != i + 3) return 9;
    if (rfm(Q9A_I_OPEN, 0, (void *)"/DD/empty", 0) != -200) return 10;
    put("RFM binary, bounds, inheritance, dup and exit cleanup checks passed\r\n");
    return 0;
}
