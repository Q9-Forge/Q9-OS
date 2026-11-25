//-------------------------------------------------------------------------------------------------
// File:         test_q9m68k_traplink.c
//
// Description:  Host test of q9m68k_traplink.c (Q$TLink): trap table slot check, module search,
//               conditional memory request and header field evaluation. Q9M_ModDirLinkByName and
//               Q9M_ProcSRqMem are counting stubs (tested in their own suites). Q9_u32 has 8 bytes
//               on this host: the scratch cells get $40 distances, while the three trap table
//               fields keep their fixed 4-byte distances; the ascending write order leaves the low
//               4 bytes of every field in place, so the fields are read back as plain 4-byte
//               values.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version in Q9-OS                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------

#include <stdio.h>
#include <string.h>

static unsigned char g_fakeGlobals[0x4000];
static unsigned char g_fakeModule[0x100];

// Q9_D_PROC points to a pointer field at the start of g_fakeGlobals; the trap table offset ($2D8)
// and the size table base ($38C) come from q9m68k_traplink.c.
#define Q9_D_PROC                ((unsigned long)(g_fakeGlobals + 0x000))

// Q9_D_PROC is the address of a POINTER field (curProc = Q9M_GetU32(Q9_D_PROC)), so the fake
// descriptor needs its own, separate address.
#define Q9M_FAKE_PROCDESC        ((unsigned long)(g_fakeGlobals + 0x2000))

#define Q9M_TLINK_SCRATCH_TRAPNUM   ((unsigned long)(g_fakeGlobals + 0x800))
#define Q9M_TLINK_SCRATCH_MEMOVR    ((unsigned long)(g_fakeGlobals + 0x840))
#define Q9M_TLINK_SCRATCH_NAMEPTR   ((unsigned long)(g_fakeGlobals + 0x880))
#define Q9M_TLINK_SCRATCH_PASTNAME  ((unsigned long)(g_fakeGlobals + 0x8C0))
#define Q9M_TLINK_SCRATCH_MODPTR    ((unsigned long)(g_fakeGlobals + 0x900))
#define Q9M_TLINK_SCRATCH_EXECENTRY ((unsigned long)(g_fakeGlobals + 0x940))
#define Q9M_TLINK_SCRATCH_INITENTRY ((unsigned long)(g_fakeGlobals + 0x980))
#define Q9M_TLINK_SCRATCH_STATICPTR ((unsigned long)(g_fakeGlobals + 0x9C0))
#define Q9M_TLINK_SCRATCH_ERROR     ((unsigned long)(g_fakeGlobals + 0xA00))
#define Q9M_TLINK_SCRATCH_SUCCESS   ((unsigned long)(g_fakeGlobals + 0xA40))

// Counting/configurable stubs for the two real dependencies. Q9_u32/Q9_u16 come only with the
// include below, so plain "unsigned long"/"unsigned short" here (identical types).
static unsigned long g_modDirHdr = 0;  // 0 = "not found"
static int           g_modDirCalls = 0;
static char          g_modDirLastName[64];
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ModDirLinkByName
// Description:  Stub: records the name and returns the preset header.
// Parameter:    unsigned short desiredTyLang
//               const char *name
// Return:       unsigned long
//-------------------------------------------------------------------------------------------------
unsigned long Q9M_ModDirLinkByName(unsigned short desiredTyLang, const char *name)
{
    (void)desiredTyLang;
    g_modDirCalls++;
    strncpy(g_modDirLastName, name, sizeof(g_modDirLastName) - 1);
    g_modDirLastName[sizeof(g_modDirLastName) - 1] = 0;
    return g_modDirHdr;
}

static int           g_unlinkCalls = 0;
static unsigned long g_unlinkLastHdr = 0;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ModDirUnlinkByHeader
// Description:  Stub: counts unlinks.
// Parameter:    unsigned long hdrAddr
// Return:       unsigned long
//-------------------------------------------------------------------------------------------------
unsigned long Q9M_ModDirUnlinkByHeader(unsigned long hdrAddr)
{
    g_unlinkCalls++;
    g_unlinkLastHdr = hdrAddr;
    return 0;
}

static int           g_srqmemReturn = 1;
static unsigned long g_srqmemOutAddr = 0;
static unsigned long g_srqmemOutSize = 0;
// Q$TLink clears the static memory, so the stub results must be real writable memory.
static unsigned char g_tlinkStaticA[1024];
static unsigned char g_tlinkStaticB[1024];
#define TLINK_STATIC_A ((unsigned long)g_tlinkStaticA)
#define TLINK_STATIC_B ((unsigned long)g_tlinkStaticB)
static unsigned short g_srqmemOutError = 0;
static unsigned long g_srqmemLastRequested = 0;
static int           g_srqmemCalls = 0;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcSRqMem
// Description:  Stub: returns the preset memory request result.
// Parameter:    unsigned long requestedSize
//               unsigned long *outAddr
//               unsigned long *outSize
//               unsigned short *outError
// Return:       int
//-------------------------------------------------------------------------------------------------
int Q9M_ProcSRqMem(unsigned long requestedSize, unsigned long *outAddr, unsigned long *outSize, unsigned short *outError)
{
    g_srqmemCalls++;
    g_srqmemLastRequested = requestedSize;
    *outAddr = g_srqmemOutAddr;
    *outSize = g_srqmemOutSize;
    *outError = g_srqmemOutError;
    return g_srqmemReturn;
}

static int           g_srtmemCalls = 0;
static unsigned long g_srtmemLastAddr = 0;
static unsigned long g_srtmemLastSize = 0;
//-------------------------------------------------------------------------------------------------
// Function:     Q9M_ProcSRtMem
// Description:  Stub: records the returned block.
// Parameter:    unsigned long addr
//               unsigned long size
// Return:       void
//-------------------------------------------------------------------------------------------------
void Q9M_ProcSRtMem(unsigned long addr, unsigned long size)
{
    g_srtmemCalls++;
    g_srtmemLastAddr = addr;
    g_srtmemLastSize = size;
}

#include "q9m68k_traplink.c"

static int g_failures = 0;

//-------------------------------------------------------------------------------------------------
// Function:     checkU32
// Description:  Compares a value with the expected one and counts failures.
// Parameter:    const char *label
//               unsigned long got
//               unsigned long want
// Return:       void
//-------------------------------------------------------------------------------------------------
static void checkU32(const char *label, unsigned long got, unsigned long want)
{
    if (got != want) {
        printf("FAIL %s: got=0x%lx want=0x%lx\n", label, got, want);
        g_failures++;
    } else {
        printf("ok   %s\n", label);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     checkStr
// Description:  Compares a string with the expected one and counts failures.
// Parameter:    const char *label
//               const char *got
//               const char *want
// Return:       void
//-------------------------------------------------------------------------------------------------
static void checkStr(const char *label, const char *got, const char *want)
{
    if (strcmp(got, want) != 0) {
        printf("FAIL %s: got=\"%s\" want=\"%s\"\n", label, got, want);
        g_failures++;
    } else {
        printf("ok   %s\n", label);
    }
}

// Reads a trap table field as a plain 4-byte little-endian value (Q9M_GetU32 reads 8 bytes here).
//-------------------------------------------------------------------------------------------------
// Function:     readSlotField
// Description:  Reads a 4-byte trap table field.
// Parameter:    unsigned long slotAddr
//               unsigned long fieldOff
// Return:       unsigned long
//-------------------------------------------------------------------------------------------------
static unsigned long readSlotField(unsigned long slotAddr, unsigned long fieldOff)
{
    unsigned char *p = (unsigned char *)(slotAddr + fieldOff);
    return (unsigned long)p[0] | ((unsigned long)p[1] << 8) |
           ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}

//-------------------------------------------------------------------------------------------------
// Function:     putLE32
// Description:  Writes a little-endian long.
// Parameter:    unsigned long addr
//               unsigned long value
// Return:       void
//-------------------------------------------------------------------------------------------------
static void putLE32(unsigned long addr, unsigned long value)
{
    unsigned char *p = (unsigned char *)addr;
    p[0] = (unsigned char)value;
    p[1] = (unsigned char)(value >> 8);
    p[2] = (unsigned char)(value >> 16);
    p[3] = (unsigned char)(value >> 24);
}

//-------------------------------------------------------------------------------------------------
// Function:     getLE32
// Description:  Reads a little-endian long.
// Parameter:    unsigned long addr
// Return:       unsigned long
//-------------------------------------------------------------------------------------------------
static unsigned long getLE32(unsigned long addr)
{
    const unsigned char *p = (const unsigned char *)addr;
    return (unsigned long)p[0] | ((unsigned long)p[1] << 8) |
           ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}

//-------------------------------------------------------------------------------------------------
// Function:     slotAddrFor
// Description:  Returns the trap table slot address of a trap number.
// Parameter:    unsigned long trapNum
// Return:       unsigned long
//-------------------------------------------------------------------------------------------------
static unsigned long slotAddrFor(unsigned long trapNum)
{
    return Q9M_FAKE_PROCDESC + Q9M_PROCDESC_TRAPTBL_OFF + (trapNum - 1UL) * Q9M_TRAPTBL_ENTRY_SIZE;
}

// Builds a fake module header fragment: a big-endian long at the fixed offsets of the exec,
// memory and init fields, as Q9M_TLinkReadU32BE expects.
//-------------------------------------------------------------------------------------------------
// Function:     setModuleField
// Description:  Stores a big-endian long in the fake module.
// Parameter:    unsigned long fieldOff
//               unsigned long value
// Return:       void
//-------------------------------------------------------------------------------------------------
static void setModuleField(unsigned long fieldOff, unsigned long value)
{
    unsigned char *p = g_fakeModule + fieldOff;
    p[0] = (unsigned char)(value >> 24);
    p[1] = (unsigned char)(value >> 16);
    p[2] = (unsigned char)(value >> 8);
    p[3] = (unsigned char)value;
}

// For the init refs test (case 9): MS word, count and offset are 16 bits each.
//-------------------------------------------------------------------------------------------------
// Function:     putBE16
// Description:  Writes a big-endian word.
// Parameter:    unsigned long addr
//               unsigned value
// Return:       void
//-------------------------------------------------------------------------------------------------
static void putBE16(unsigned long addr, unsigned value)
{
    unsigned char *p = (unsigned char *)addr;
    p[0] = (unsigned char)(value >> 8);
    p[1] = (unsigned char)value;
}

// Big-endian read, to check the values relocated by Q9M_ApplyInitializedData.
//-------------------------------------------------------------------------------------------------
// Function:     getBE32
// Description:  Reads a big-endian long.
// Parameter:    unsigned long addr
// Return:       unsigned long
//-------------------------------------------------------------------------------------------------
static unsigned long getBE32(unsigned long addr)
{
    const unsigned char *p = (const unsigned char *)addr;
    return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) |
           ((unsigned long)p[2] << 8) | (unsigned long)p[3];
}

//-------------------------------------------------------------------------------------------------
// Function:     resetAll
// Description:  Resets all test memory and stubs.
// Parameter:    none
// Return:       void
//-------------------------------------------------------------------------------------------------
static void resetAll(void)
{
    memset(g_fakeGlobals, 0, sizeof(g_fakeGlobals));
    memset(g_fakeModule, 0, sizeof(g_fakeModule));
    *(unsigned long *)Q9_D_PROC = Q9M_FAKE_PROCDESC;  // pointer field of the current process
    g_modDirHdr = 0;
    g_modDirCalls = 0;
    g_modDirLastName[0] = 0;
    g_srqmemReturn = 1;
    g_srqmemOutAddr = 0;
    g_srqmemOutSize = 0;
    g_srqmemOutError = 0;
    g_srqmemLastRequested = 0;
    g_srqmemCalls = 0;
    g_unlinkCalls = 0;
    g_unlinkLastHdr = 0;
    g_srtmemCalls = 0;
    g_srtmemLastAddr = 0;
    g_srtmemLastSize = 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Runs all cases.
// Parameter:    none
// Return:       int
//-------------------------------------------------------------------------------------------------
int main(void)
{
    unsigned long pastName, modPtr, execEntry, initEntry, staticPtr;
    unsigned short err;
    int ok;

    // Case 1: success without own static memory (module memory 0, no caller override).
    {
        resetAll();
        strcpy((char *)g_fakeGlobals + 0x1000, "csl");
        setModuleField(Q9M_MH_EXEC, 0x40UL);
        setModuleField(Q9M_MH_MEM, 0UL);
        setModuleField(Q9M_MH_INIT, 0x50UL);
        g_modDirHdr = (unsigned long)g_fakeModule;

        ok = Q9M_ProcTLink(13UL, 0UL, (unsigned long)(g_fakeGlobals + 0x1000),
                            &pastName, &modPtr, &execEntry, &initEntry, &staticPtr, &err);
        checkU32("C1: success (result 1)", (unsigned long)ok, 1);
        checkU32("C1: module pointer == fake header", modPtr, (unsigned long)g_fakeModule);
        checkU32("F1: ExecEntry == hdr+0x40", execEntry, (unsigned long)g_fakeModule + 0x40UL);
        checkU32("F1: InitEntry == hdr+0x50", initEntry, (unsigned long)g_fakeModule + 0x50UL);
        checkU32("C1: no static memory requested", staticPtr, 0);
        checkU32("C1: Q9M_ProcSRqMem NOT called (module memory 0, no override)",
                 (unsigned long)g_srqmemCalls, 0);
        checkU32("C1: past name points behind \"csl\\0\" (4 bytes)",
                 pastName, (unsigned long)(g_fakeGlobals + 0x1000 + 4));
        checkStr("C1: Q9M_ModDirLinkByName got the real name", g_modDirLastName, "csl");

        // The trap table fields are 32 bits wide; a host pointer can exceed 32 bits, so only the
        // low 32 bits are compared.
        checkU32("C1: trap table slot 13 ModPtr set",
                 readSlotField(slotAddrFor(13UL), Q9M_TRAPTBL_OFF_MODPTR),
                 (unsigned long)g_fakeModule & 0xFFFFFFFFUL);
        checkU32("C1: trap table slot 13 ExecEntry set",
                 readSlotField(slotAddrFor(13UL), Q9M_TRAPTBL_OFF_EXECENTRY),
                 ((unsigned long)g_fakeModule + 0x40UL) & 0xFFFFFFFFUL);
        checkU32("C1: trap table slot 13 StaticPtr == 0",
                 readSlotField(slotAddrFor(13UL), Q9M_TRAPTBL_OFF_STATICPTR), 0);
    }

    // Case 2: trap number outside 1-15: $E1, no module search.
    {
        resetAll();
        ok = Q9M_ProcTLink(0UL, 0UL, (unsigned long)(g_fakeGlobals + 0x1000),
                            &pastName, &modPtr, &execEntry, &initEntry, &staticPtr, &err);
        checkU32("C2a: trapNum=0 -> failure", (unsigned long)ok, 0);
        checkU32("C2a: $E1 (parameter error)", err, 0x00E1UL);
        checkU32("C2a: Q9M_ModDirLinkByName NOT called", (unsigned long)g_modDirCalls, 0);

        resetAll();
        ok = Q9M_ProcTLink(16UL, 0UL, (unsigned long)(g_fakeGlobals + 0x1000),
                            &pastName, &modPtr, &execEntry, &initEntry, &staticPtr, &err);
        checkU32("C2b: trapNum=16 -> failure", (unsigned long)ok, 0);
        checkU32("C2b: $E1 (parameter error)", err, 0x00E1UL);
    }

    // Case 3: trap slot already taken: $D1, no module search (the collision check comes first).
    {
        resetAll();
        // Mark slot 5 as taken by hand (ModPtr != 0).
        {
            unsigned char *p = (unsigned char *)(slotAddrFor(5UL) + Q9M_TRAPTBL_OFF_MODPTR);
            p[0] = 0; p[1] = 0; p[2] = 0x12; p[3] = 0x34;
        }
        ok = Q9M_ProcTLink(5UL, 0UL, (unsigned long)(g_fakeGlobals + 0x1000),
                            &pastName, &modPtr, &execEntry, &initEntry, &staticPtr, &err);
        checkU32("C3: already taken slot -> failure", (unsigned long)ok, 0);
        checkU32("C3: $D1 (module busy)", err, 0x00D1UL);
        checkU32("C3: Q9M_ModDirLinkByName NOT called", (unsigned long)g_modDirCalls, 0);
    }

    // Case 4: module not found: $DD.
    {
        resetAll();
        g_modDirHdr = 0;
        ok = Q9M_ProcTLink(1UL, 0UL, (unsigned long)(g_fakeGlobals + 0x1000),
                            &pastName, &modPtr, &execEntry, &initEntry, &staticPtr, &err);
        checkU32("C4: module not found -> failure", (unsigned long)ok, 0);
        checkU32("C4: $DD (module not found)", err, 0x00DDUL);
        checkU32("C4: trap table slot 1 stays free",
                 readSlotField(slotAddrFor(1UL), Q9M_TRAPTBL_OFF_MODPTR), 0);
    }

    // Case 5: module memory != 0 (no caller override): Q9M_ProcSRqMem MUST be called with exactly
    // this size.
    {
        resetAll();
        setModuleField(Q9M_MH_EXEC, 0x40UL);
        setModuleField(Q9M_MH_MEM, 256UL);
        setModuleField(Q9M_MH_INIT, 0x50UL);
        g_modDirHdr = (unsigned long)g_fakeModule;
        g_srqmemReturn = 1;
        g_srqmemOutAddr = TLINK_STATIC_A;
        g_srqmemOutSize = 256UL;

        ok = Q9M_ProcTLink(7UL, 0UL, (unsigned long)(g_fakeGlobals + 0x1000),
                            &pastName, &modPtr, &execEntry, &initEntry, &staticPtr, &err);
        checkU32("C5: success with module memory", (unsigned long)ok, 1);
        checkU32("C5: Q9M_ProcSRqMem called with the module memory size (256)",
                 g_srqmemLastRequested, 256UL);
        checkU32("C5: staticPtr == result of Q9M_ProcSRqMem", staticPtr, TLINK_STATIC_A);
        checkU32("C5: trap table slot 7 StaticPtr set",
                 readSlotField(slotAddrFor(7UL), Q9M_TRAPTBL_OFF_STATICPTR),
                 (unsigned long)(unsigned int)TLINK_STATIC_A);  // the slot field is 32 bits wide
    }

    // Case 6: the caller override (D1.l) is ADDITIONAL memory: module memory (256) + D1 (512)
    // = 768.
    {
        resetAll();
        setModuleField(Q9M_MH_EXEC, 0x40UL);
        setModuleField(Q9M_MH_MEM, 256UL);
        setModuleField(Q9M_MH_INIT, 0x50UL);
        g_modDirHdr = (unsigned long)g_fakeModule;
        g_srqmemReturn = 1;
        g_srqmemOutAddr = TLINK_STATIC_B;
        g_srqmemOutSize = 768UL;

        ok = Q9M_ProcTLink(2UL, 512UL, (unsigned long)(g_fakeGlobals + 0x1000),
                            &pastName, &modPtr, &execEntry, &initEntry, &staticPtr, &err);
        checkU32("C6: success with caller override", (unsigned long)ok, 1);
        checkU32("C6: module memory (256) + override (512) requested",
                 g_srqmemLastRequested, 768UL);
    }

    // Case 6b: a small override is ADDED too, not replaced (a shell passes D1 = $30 for a module
    // with memory $2690).
    {
        resetAll();
        setModuleField(Q9M_MH_EXEC, 0x40UL);
        setModuleField(Q9M_MH_MEM, 256UL);
        setModuleField(Q9M_MH_INIT, 0x50UL);
        g_modDirHdr = (unsigned long)g_fakeModule;
        g_srqmemReturn = 1;
        g_srqmemOutAddr = TLINK_STATIC_B;
        g_srqmemOutSize = 320UL;

        ok = Q9M_ProcTLink(2UL, 64UL, (unsigned long)(g_fakeGlobals + 0x1000),
                            &pastName, &modPtr, &execEntry, &initEntry, &staticPtr, &err);
        checkU32("C6b: success", (unsigned long)ok, 1);
        checkU32("C6b: module memory (256) + override (64) requested, not just 64",
                 g_srqmemLastRequested, 320UL);
    }

    // Case 7: the memory request fails: the error code is passed on, the trap table stays
    // unchanged.
    {
        resetAll();
        setModuleField(Q9M_MH_EXEC, 0x40UL);
        setModuleField(Q9M_MH_MEM, 256UL);
        setModuleField(Q9M_MH_INIT, 0x50UL);
        g_modDirHdr = (unsigned long)g_fakeModule;
        g_srqmemReturn = 0;
        g_srqmemOutError = 0x00CFUL;  // memory full, as in test_q9m68k_sysmem.c

        ok = Q9M_ProcTLink(3UL, 0UL, (unsigned long)(g_fakeGlobals + 0x1000),
                            &pastName, &modPtr, &execEntry, &initEntry, &staticPtr, &err);
        checkU32("C7: memory request failed -> failure", (unsigned long)ok, 0);
        checkU32("C7: error code passed on ($CF)", err, 0x00CFUL);
        checkU32("C7: trap table slot 3 stays free",
                 readSlotField(slotAddrFor(3UL), Q9M_TRAPTBL_OFF_MODPTR), 0);
        // The link reference taken must be returned, else the module stays linked forever.
        checkU32("C7: module link returned (exactly one unlink)", (unsigned long)g_unlinkCalls, 1);
        checkU32("C7: unlink on the module header", g_unlinkLastHdr, (unsigned long)g_fakeModule);
        checkU32("C7: no module pointer to the caller", modPtr, 0);
    }

    // Case 8: bridge Q9M_SysTLinkImpl: scratch cells in, real call, scratch cells out.
    {
        resetAll();
        strcpy((char *)g_fakeGlobals + 0x1000, "csl");
        setModuleField(Q9M_MH_EXEC, 0x40UL);
        setModuleField(Q9M_MH_MEM, 0UL);
        setModuleField(Q9M_MH_INIT, 0x50UL);
        g_modDirHdr = (unsigned long)g_fakeModule;

        *(unsigned long *)Q9M_TLINK_SCRATCH_TRAPNUM = 13UL;
        *(unsigned long *)Q9M_TLINK_SCRATCH_MEMOVR = 0UL;
        *(unsigned long *)Q9M_TLINK_SCRATCH_NAMEPTR = (unsigned long)(g_fakeGlobals + 0x1000);

        Q9M_SysTLinkImpl();

        checkU32("C8: bridge reports success", *(unsigned long *)Q9M_TLINK_SCRATCH_SUCCESS, 1);
        checkU32("C8: bridge returns ModPtr", *(unsigned long *)Q9M_TLINK_SCRATCH_MODPTR,
                 (unsigned long)g_fakeModule);
        checkU32("C8: bridge returns ExecEntry", *(unsigned long *)Q9M_TLINK_SCRATCH_EXECENTRY,
                 (unsigned long)g_fakeModule + 0x40UL);
        checkU32("C8: bridge returns InitEntry", *(unsigned long *)Q9M_TLINK_SCRATCH_INITENTRY,
                 (unsigned long)g_fakeModule + 0x50UL);

        // Second call for the same trap (13): the slot is taken now, the bridge must report the
        // error.
        Q9M_SysTLinkImpl();
        checkU32("C8b: second call on a taken slot -> failure",
                 *(unsigned long *)Q9M_TLINK_SCRATCH_SUCCESS, 0);
        checkU32("C8b: $D1 (module busy)", *(unsigned long *)Q9M_TLINK_SCRATCH_ERROR, 0x00D1UL);
    }

    // Case 9: init data/init refs of the trap module itself (same table layout as case 5 in
    // test_q9m68k_firstproc.c), checked against the real staticPtr (data is really written, so a
    // dereferenceable host pointer is needed). Layout in g_fakeModule:
    //   init data @ $60: target offset $10, count 8, payload [5, 3]
    //   init refs @ $70: group 1 (code) offset $14, group 2 (data) offset $10, each with its own
    //                    terminator.
    {
        unsigned long staticMem = (unsigned long)(g_fakeGlobals + 0x2800);  // real, free area
        unsigned long relocatedData, relocatedCode;

        resetAll();
        setModuleField(0x04UL, 0x100UL);  // module size (the tables must lie in the module)
        setModuleField(Q9M_MH_EXEC, 0x40UL);
        setModuleField(Q9M_MH_MEM, 0x40UL);  // 64: enough for data offsets $10/$14
        setModuleField(Q9M_MH_INIT, 0x50UL);
        setModuleField(Q9M_MH_IDATA, 0x60UL);
        setModuleField(Q9M_MH_IREFS, 0x70UL);
        setModuleField(0x60UL, 0x10UL);  // init data entry: target offset $10
        setModuleField(0x64UL, 8UL);  // init data entry: byte count = 8
        setModuleField(0x68UL, 5UL);  // payload[0]: later data pointer
        setModuleField(0x6CUL, 3UL);  // payload[4]: later code pointer
        putBE16((unsigned long)g_fakeModule + 0x70UL, 0);  // group 1 (code): MS = 0
        putBE16((unsigned long)g_fakeModule + 0x72UL, 1);  // group 1: count = 1
        putBE16((unsigned long)g_fakeModule + 0x74UL, 0x14);  // group 1: offset $14
        putBE16((unsigned long)g_fakeModule + 0x76UL, 0);  // group 1: terminator MS = 0
        putBE16((unsigned long)g_fakeModule + 0x78UL, 0);  // group 1: terminator count = 0
        putBE16((unsigned long)g_fakeModule + 0x7AUL, 0);  // group 2 (data): MS = 0
        putBE16((unsigned long)g_fakeModule + 0x7CUL, 1);  // group 2: count = 1
        putBE16((unsigned long)g_fakeModule + 0x7EUL, 0x10);  // group 2: offset $10
        putBE16((unsigned long)g_fakeModule + 0x80UL, 0);  // group 2: terminator MS = 0
        putBE16((unsigned long)g_fakeModule + 0x82UL, 0);  // group 2: terminator count = 0
        g_modDirHdr = (unsigned long)g_fakeModule;
        g_srqmemReturn = 1;
        g_srqmemOutAddr = staticMem;
        g_srqmemOutSize = 0x40UL;

        ok = Q9M_ProcTLink(5UL, 0UL, (unsigned long)(g_fakeGlobals + 0x1000),
                            &pastName, &modPtr, &execEntry, &initEntry, &staticPtr, &err);
        checkU32("C9: success", (unsigned long)ok, 1);
        checkU32("C9: staticPtr == result of Q9M_ProcSRqMem", staticPtr, staticMem);

        relocatedData = getBE32(staticMem + 0x10);
        relocatedCode = getBE32(staticMem + 0x14);
        // Expected values cut to 32 bits: Q9M_ApplyInitializedData writes the relocated values
        // byte by byte (4 bytes only), see test_q9m68k_firstproc.c.
        checkU32("C9: init data copied AND relocated by init refs (data group) (5+staticPtr)",
                 relocatedData, (unsigned long)(unsigned int)(5UL + staticMem));
        checkU32("C9: init data copied AND relocated by init refs (code group) (3+hdrAddr)",
                 relocatedCode, (unsigned long)(unsigned int)(3UL + (unsigned long)g_fakeModule));
    }

    // Case 9b: invalid init data: Q$TLink returns static memory and module link and reports $CD.
    {
        unsigned long staticMem = (unsigned long)(g_fakeGlobals + 0x2800);

        resetAll();
        setModuleField(0x04UL, 0x100UL);
        setModuleField(Q9M_MH_EXEC, 0x40UL);
        setModuleField(Q9M_MH_MEM, 0x40UL);
        setModuleField(Q9M_MH_INIT, 0x50UL);
        setModuleField(Q9M_MH_IDATA, 0x60UL);
        setModuleField(Q9M_MH_IREFS, 0x70UL);
        setModuleField(0x60UL, 0x10UL);
        setModuleField(0x64UL, 0x1000UL);  // byte count far behind the init refs (and the 64-byte block)
        g_modDirHdr = (unsigned long)g_fakeModule;
        g_srqmemReturn = 1;
        g_srqmemOutAddr = staticMem;
        g_srqmemOutSize = 0x40UL;

        ok = Q9M_ProcTLink(6UL, 0UL, (unsigned long)(g_fakeGlobals + 0x1000),
                            &pastName, &modPtr, &execEntry, &initEntry, &staticPtr, &err);
        checkU32("C9b: invalid init data -> failure", (unsigned long)ok, 0);
        checkU32("C9b: $CD (bad module id)", err, 0x00CDUL);
        checkU32("C9b: static memory returned (exactly once)", (unsigned long)g_srtmemCalls, 1);
        checkU32("C9b: the requested block", g_srtmemLastAddr, staticMem);
        checkU32("C9b: in the granted size", g_srtmemLastSize, 0x40UL);
        checkU32("C9b: module link returned (exactly one unlink)", (unsigned long)g_unlinkCalls, 1);
        checkU32("C9b: no module pointer to the caller", modPtr, 0);
        checkU32("C9b: trap table slot 6 stays free",
                 readSlotField(slotAddrFor(6UL), Q9M_TRAPTBL_OFF_MODPTR), 0);
    }

    // Case 11: Q9M_ProcTrapReleaseAll clears all slots; Q$Chain calls it so the new program can
    // enter its own trap module by Q$TLink instead of getting $D1.
    {
        Q9M_SetU32(slotAddrFor(3UL) + Q9M_TRAPTBL_OFF_MODPTR, (unsigned long)g_fakeModule);
        Q9M_SetU32(slotAddrFor(3UL) + Q9M_TRAPTBL_OFF_EXECENTRY, 0x1234UL);
        Q9M_SetU32(slotAddrFor(15UL) + Q9M_TRAPTBL_OFF_MODPTR, (unsigned long)g_fakeModule);
        Q9M_ProcTrapReleaseAll(Q9M_FAKE_PROCDESC);
        checkU32("C11: slot 3 module released", readSlotField(slotAddrFor(3UL), Q9M_TRAPTBL_OFF_MODPTR), 0);
        checkU32("C11: slot 3 entry cleared", readSlotField(slotAddrFor(3UL), Q9M_TRAPTBL_OFF_EXECENTRY), 0);
        checkU32("C11: slot 15 module released", readSlotField(slotAddrFor(15UL), Q9M_TRAPTBL_OFF_MODPTR), 0);
    }

    // Case 12: Q$TLink (traps 1, 6, 7) does not touch the neighbouring descriptor fields:
    // intercept depth ($1CC), event min ($1D0), event max ($1D4), signal level ($210), debugger
    // fields ($2C0..$2D7) and resume trap ($3F8).
    {
        unsigned long s_icptDepth = 0xA1B2C3D4UL;
        unsigned long s_evMin     = 0xB1C2D3E4UL;
        unsigned long s_evMax     = 0xC1D2E3F4UL;
        unsigned long s_sigLvl    = 0xD1E2F3A4UL;
        unsigned long s_dbgActive = 0xE1F2A3B4UL;
        unsigned long s_dbgBpList = 0xF1A2B3C4UL;
        unsigned long s_resumeTrp = 0x12345678UL;
        unsigned long fakeModExpected = (unsigned long)(unsigned int)(unsigned long)g_fakeModule;

        // C12a: trap 1
        resetAll();
        strcpy((char *)g_fakeGlobals + 0x1000, "traplib1");
        putLE32(Q9M_FAKE_PROCDESC + 0x1CCUL, s_icptDepth);
        putLE32(Q9M_FAKE_PROCDESC + 0x1D0UL, s_evMin);
        putLE32(Q9M_FAKE_PROCDESC + 0x1D4UL, s_evMax);
        putLE32(Q9M_FAKE_PROCDESC + 0x210UL, s_sigLvl);
        putLE32(Q9M_FAKE_PROCDESC + 0x2C0UL, s_dbgActive);
        putLE32(Q9M_FAKE_PROCDESC + 0x2D4UL, s_dbgBpList);
        putLE32(Q9M_FAKE_PROCDESC + 0x3F8UL, s_resumeTrp);

        setModuleField(0x04UL, 0x100UL);
        setModuleField(Q9M_MH_EXEC, 0x40UL);
        setModuleField(Q9M_MH_MEM, 0x20UL);
        setModuleField(Q9M_MH_INIT, 0x00UL);
        g_modDirHdr = (unsigned long)g_fakeModule;
        g_srqmemReturn = 1;
        g_srqmemOutAddr = (unsigned long)(g_fakeGlobals + 0x2400);
        g_srqmemOutSize = 0x20UL;

        ok = Q9M_ProcTLink(1UL, 0UL, (unsigned long)(g_fakeGlobals + 0x1000),
                           &pastName, &modPtr, &execEntry, &initEntry, &staticPtr, &err);
        checkU32("C12a: Trap 1 TLink success", (unsigned long)ok, 1);
        checkU32("C12a: Slot 1 ModPtr at $2D8", readSlotField(slotAddrFor(1UL), Q9M_TRAPTBL_OFF_MODPTR), fakeModExpected);
        checkU32("C12a: size table trap1 at $38C", readSlotField(Q9M_FAKE_PROCDESC + Q9M_TRAPTBL_SIZE_BASE, 0), 0x20UL);
        checkU32("C12a after trap1: P$IcptDepth ($1CC) intact", getLE32(Q9M_FAKE_PROCDESC + 0x1CCUL), s_icptDepth);
        checkU32("C12a after trap1: EvMin ($1D0) intact", getLE32(Q9M_FAKE_PROCDESC + 0x1D0UL), s_evMin);
        checkU32("C12a after trap1: EvMax ($1D4) intact", getLE32(Q9M_FAKE_PROCDESC + 0x1D4UL), s_evMax);
        checkU32("C12a after trap1: P$SigLvl ($210) intact", getLE32(Q9M_FAKE_PROCDESC + 0x210UL), s_sigLvl);
        checkU32("C12a after trap1: P$DbgActive ($2C0) intact", getLE32(Q9M_FAKE_PROCDESC + 0x2C0UL), s_dbgActive);
        checkU32("C12a after trap1: P$DbgBpList ($2D4) intact", getLE32(Q9M_FAKE_PROCDESC + 0x2D4UL), s_dbgBpList);
        checkU32("C12a after trap1: ResumeTrap ($3F8) intact", getLE32(Q9M_FAKE_PROCDESC + 0x3F8UL), s_resumeTrp);

        Q9M_ProcTrapReleaseAll(Q9M_FAKE_PROCDESC);
        checkU32("C12a after release:Slot 1 cleared", readSlotField(slotAddrFor(1UL), Q9M_TRAPTBL_OFF_MODPTR), 0);
        checkU32("C12a after release:P$IcptDepth ($1CC) intact", getLE32(Q9M_FAKE_PROCDESC + 0x1CCUL), s_icptDepth);
        checkU32("C12a after release:EvMin ($1D0) intact", getLE32(Q9M_FAKE_PROCDESC + 0x1D0UL), s_evMin);
        checkU32("C12a after release:EvMax ($1D4) intact", getLE32(Q9M_FAKE_PROCDESC + 0x1D4UL), s_evMax);
        checkU32("C12a after release:P$SigLvl ($210) intact", getLE32(Q9M_FAKE_PROCDESC + 0x210UL), s_sigLvl);
        checkU32("C12a after release:P$DbgActive ($2C0) intact", getLE32(Q9M_FAKE_PROCDESC + 0x2C0UL), s_dbgActive);
        checkU32("C12a after release:P$DbgBpList ($2D4) intact", getLE32(Q9M_FAKE_PROCDESC + 0x2D4UL), s_dbgBpList);
        checkU32("C12a after release:ResumeTrap ($3F8) intact", getLE32(Q9M_FAKE_PROCDESC + 0x3F8UL), s_resumeTrp);

        // C12b: trap 6
        resetAll();
        strcpy((char *)g_fakeGlobals + 0x1000, "traplib6");
        putLE32(Q9M_FAKE_PROCDESC + 0x1CCUL, s_icptDepth);
        putLE32(Q9M_FAKE_PROCDESC + 0x1D0UL, s_evMin);
        putLE32(Q9M_FAKE_PROCDESC + 0x1D4UL, s_evMax);
        putLE32(Q9M_FAKE_PROCDESC + 0x210UL, s_sigLvl);
        putLE32(Q9M_FAKE_PROCDESC + 0x2C0UL, s_dbgActive);
        putLE32(Q9M_FAKE_PROCDESC + 0x2D4UL, s_dbgBpList);
        putLE32(Q9M_FAKE_PROCDESC + 0x3F8UL, s_resumeTrp);

        setModuleField(0x04UL, 0x100UL);
        setModuleField(Q9M_MH_EXEC, 0x40UL);
        setModuleField(Q9M_MH_MEM, 0x20UL);
        setModuleField(Q9M_MH_INIT, 0x00UL);
        g_modDirHdr = (unsigned long)g_fakeModule;
        g_srqmemReturn = 1;
        g_srqmemOutAddr = (unsigned long)(g_fakeGlobals + 0x2500);
        g_srqmemOutSize = 0x20UL;

        ok = Q9M_ProcTLink(6UL, 0UL, (unsigned long)(g_fakeGlobals + 0x1000),
                           &pastName, &modPtr, &execEntry, &initEntry, &staticPtr, &err);
        checkU32("C12b: Trap 6 TLink success", (unsigned long)ok, 1);
        checkU32("C12b: Slot 6 ModPtr at $314", readSlotField(slotAddrFor(6UL), Q9M_TRAPTBL_OFF_MODPTR), fakeModExpected);
        checkU32("C12b: size table trap6 at $3A0", readSlotField(Q9M_FAKE_PROCDESC + Q9M_TRAPTBL_SIZE_BASE + 5*4, 0), 0x20UL);
        checkU32("C12b after trap6: P$IcptDepth ($1CC) intact", getLE32(Q9M_FAKE_PROCDESC + 0x1CCUL), s_icptDepth);
        checkU32("C12b after trap6: EvMin ($1D0) intact", getLE32(Q9M_FAKE_PROCDESC + 0x1D0UL), s_evMin);
        checkU32("C12b after trap6: EvMax ($1D4) intact", getLE32(Q9M_FAKE_PROCDESC + 0x1D4UL), s_evMax);
        checkU32("C12b after trap6: P$SigLvl ($210) intact", getLE32(Q9M_FAKE_PROCDESC + 0x210UL), s_sigLvl);
        checkU32("C12b after trap6: P$DbgActive ($2C0) intact", getLE32(Q9M_FAKE_PROCDESC + 0x2C0UL), s_dbgActive);
        checkU32("C12b after trap6: P$DbgBpList ($2D4) intact", getLE32(Q9M_FAKE_PROCDESC + 0x2D4UL), s_dbgBpList);
        checkU32("C12b after trap6: ResumeTrap ($3F8) intact", getLE32(Q9M_FAKE_PROCDESC + 0x3F8UL), s_resumeTrp);

        Q9M_ProcTrapReleaseAll(Q9M_FAKE_PROCDESC);
        checkU32("C12b after release:Slot 6 cleared", readSlotField(slotAddrFor(6UL), Q9M_TRAPTBL_OFF_MODPTR), 0);
        checkU32("C12b after release:P$IcptDepth ($1CC) intact", getLE32(Q9M_FAKE_PROCDESC + 0x1CCUL), s_icptDepth);
        checkU32("C12b after release:EvMin ($1D0) intact", getLE32(Q9M_FAKE_PROCDESC + 0x1D0UL), s_evMin);
        checkU32("C12b after release:EvMax ($1D4) intact", getLE32(Q9M_FAKE_PROCDESC + 0x1D4UL), s_evMax);
        checkU32("C12b after release:P$SigLvl ($210) intact", getLE32(Q9M_FAKE_PROCDESC + 0x210UL), s_sigLvl);
        checkU32("C12b after release:P$DbgActive ($2C0) intact", getLE32(Q9M_FAKE_PROCDESC + 0x2C0UL), s_dbgActive);
        checkU32("C12b after release:P$DbgBpList ($2D4) intact", getLE32(Q9M_FAKE_PROCDESC + 0x2D4UL), s_dbgBpList);
        checkU32("C12b after release:ResumeTrap ($3F8) intact", getLE32(Q9M_FAKE_PROCDESC + 0x3F8UL), s_resumeTrp);

        // C12c: trap 7
        resetAll();
        strcpy((char *)g_fakeGlobals + 0x1000, "traplib7");
        putLE32(Q9M_FAKE_PROCDESC + 0x1CCUL, s_icptDepth);
        putLE32(Q9M_FAKE_PROCDESC + 0x1D0UL, s_evMin);
        putLE32(Q9M_FAKE_PROCDESC + 0x1D4UL, s_evMax);
        putLE32(Q9M_FAKE_PROCDESC + 0x210UL, s_sigLvl);
        putLE32(Q9M_FAKE_PROCDESC + 0x2C0UL, s_dbgActive);
        putLE32(Q9M_FAKE_PROCDESC + 0x2D4UL, s_dbgBpList);
        putLE32(Q9M_FAKE_PROCDESC + 0x3F8UL, s_resumeTrp);

        setModuleField(0x04UL, 0x100UL);
        setModuleField(Q9M_MH_EXEC, 0x40UL);
        setModuleField(Q9M_MH_MEM, 0x20UL);
        setModuleField(Q9M_MH_INIT, 0x00UL);
        g_modDirHdr = (unsigned long)g_fakeModule;
        g_srqmemReturn = 1;
        g_srqmemOutAddr = (unsigned long)(g_fakeGlobals + 0x2600);
        g_srqmemOutSize = 0x20UL;

        ok = Q9M_ProcTLink(7UL, 0UL, (unsigned long)(g_fakeGlobals + 0x1000),
                           &pastName, &modPtr, &execEntry, &initEntry, &staticPtr, &err);
        checkU32("C12c: Trap 7 TLink success", (unsigned long)ok, 1);
        checkU32("C12c: Slot 7 ModPtr at $320", readSlotField(slotAddrFor(7UL), Q9M_TRAPTBL_OFF_MODPTR), fakeModExpected);
        checkU32("C12c: size table trap7 at $3A4", readSlotField(Q9M_FAKE_PROCDESC + Q9M_TRAPTBL_SIZE_BASE + 6*4, 0), 0x20UL);
        checkU32("C12c after trap7: P$IcptDepth ($1CC) intact", getLE32(Q9M_FAKE_PROCDESC + 0x1CCUL), s_icptDepth);
        checkU32("C12c after trap7: EvMin ($1D0) intact", getLE32(Q9M_FAKE_PROCDESC + 0x1D0UL), s_evMin);
        checkU32("C12c after trap7: EvMax ($1D4) intact", getLE32(Q9M_FAKE_PROCDESC + 0x1D4UL), s_evMax);
        checkU32("C12c after trap7: P$SigLvl ($210) intact", getLE32(Q9M_FAKE_PROCDESC + 0x210UL), s_sigLvl);
        checkU32("C12c after trap7: P$DbgActive ($2C0) intact", getLE32(Q9M_FAKE_PROCDESC + 0x2C0UL), s_dbgActive);
        checkU32("C12c after trap7: P$DbgBpList ($2D4) intact", getLE32(Q9M_FAKE_PROCDESC + 0x2D4UL), s_dbgBpList);
        checkU32("C12c after trap7: ResumeTrap ($3F8) intact", getLE32(Q9M_FAKE_PROCDESC + 0x3F8UL), s_resumeTrp);

        Q9M_ProcTrapReleaseAll(Q9M_FAKE_PROCDESC);
        checkU32("C12c after release:Slot 7 cleared", readSlotField(slotAddrFor(7UL), Q9M_TRAPTBL_OFF_MODPTR), 0);
        checkU32("C12c after release:P$IcptDepth ($1CC) intact", getLE32(Q9M_FAKE_PROCDESC + 0x1CCUL), s_icptDepth);
        checkU32("C12c after release:EvMin ($1D0) intact", getLE32(Q9M_FAKE_PROCDESC + 0x1D0UL), s_evMin);
        checkU32("C12c after release:EvMax ($1D4) intact", getLE32(Q9M_FAKE_PROCDESC + 0x1D4UL), s_evMax);
        checkU32("C12c after release:P$SigLvl ($210) intact", getLE32(Q9M_FAKE_PROCDESC + 0x210UL), s_sigLvl);
        checkU32("C12c after release:P$DbgActive ($2C0) intact", getLE32(Q9M_FAKE_PROCDESC + 0x2C0UL), s_dbgActive);
        checkU32("C12c after release:P$DbgBpList ($2D4) intact", getLE32(Q9M_FAKE_PROCDESC + 0x2D4UL), s_dbgBpList);
        checkU32("C12c after release:ResumeTrap ($3F8) intact", getLE32(Q9M_FAKE_PROCDESC + 0x3F8UL), s_resumeTrp);
    }

    if (g_failures == 0) {
        printf("ALL TESTS PASSED\n");
        return 0;
    }
    printf("%d TESTS FAILED\n", g_failures);
    return 1;
}
