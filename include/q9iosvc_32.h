//-------------------------------------------------------------------------------------------------
// File:         q9iosvc_32.h
//
// Description:  I/O services for the Q9 32-bit parameter-block ABI: service numbers and parameter
//               blocks. Every block starts with the common header (Q9_SvcHeader) and is packed to
//               2-byte boundaries. For each block there are offset constants (usable from
//               assembler and from compilers without packing control) and, for compilers that
//               support #pragma pack, a structure; both are checked against each other. Numbers
//               and layouts are part of the Q9 interface and must not change.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-25| 0.10| Initial version                                                          | cla
// 26-11-26| 0.11| Q$RdAlst: the whole list, count in/out (observed)                         | afoe
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9IOSVC_32_H
#define Q9IOSVC_32_H

// ---- service numbers ----------------------------------------------------------------------------

#define Q9_IO_FIRST       128    // first I/O service number
#define Q9_IO_ALLPD      128    // Q$AllPD    allocate a path descriptor (system state)
#define Q9_IO_GETPD      129    // Q$GetPD    find the path descriptor of a system path
#define Q9_IO_IODEL      130    // Q$IODel    check whether an I/O module is in use
#define Q9_IO_RETPD      131    // Q$RetPD    return a path descriptor (system state)
#define Q9_IO_IOFORK     132    // Q$IOFork   set up the I/O of a new process (system state)
#define Q9_IO_IOEXIT     133    // Q$IOExit   clean up the I/O of an ending process (system state)
#define Q9_IO_GIOPROC    140    // Q$GIOProc  get a pointer to the I/O process descriptor
#define Q9_IO_CIOPROC    141    // Q$CIOProc  copy the I/O process descriptor
#define Q9_IO_TRANPN     142    // Q$TranPN   translate a local into a system path number
#define Q9_IO_ALIAS      144    // Q$Alias    define an alias for a path list
#define Q9_IO_SGETSTAT   145    // Q$SGetSt   get status of a system path (block of Q$GetStt)
#define Q9_IO_RDALST     146    // Q$RdAlst   read the alias list
#define Q9_IO_GETDL      147    // Q$GetDL    get the device list
#define Q9_IO_EXPIOPT    148    // Q$ExpIOPT  expand the path table of a process
#define Q9_IO_ATTACH     150    // Q$Attach   attach a device
#define Q9_IO_CHGDIR     151    // Q$ChgDir   change the default directory
#define Q9_IO_CLOSE      152    // Q$Close    close a path
#define Q9_IO_CREATE     153    // Q$Create   create a file and open it
#define Q9_IO_DELETE     154    // Q$Delete   delete a file
#define Q9_IO_DETACH     155    // Q$Detach   detach a device
#define Q9_IO_DUP        156    // Q$Dup      duplicate a path
#define Q9_IO_GETSTAT    157    // Q$GetStt   get status of a path
#define Q9_IO_MAKDIR     158    // Q$MakDir   make a directory
#define Q9_IO_OPEN       159    // Q$Open     open a file or device
#define Q9_IO_READ       160    // Q$Read     read data
#define Q9_IO_READLN     161    // Q$ReadLn   read a line
#define Q9_IO_SEEK       162    // Q$Seek     set the file position
#define Q9_IO_SETSTAT    163    // Q$SetStt   set status of a path
#define Q9_IO_WRITE      164    // Q$Write    write data
#define Q9_IO_WRITLN     165    // Q$WritLn   write a line
#define Q9_IO_PERR       168    /* u32 path at 12, packed error at 16 */
#define Q9_IO_CONFIG     166    // Q$Config   configure the I/O system
#define Q9_IO_SLM        167    // Q$SLM      system call of the visual analyzer

// ---- common header ------------------------------------------------------------------------------

#define Q9_PB_CODE         0     // u16 service number
#define Q9_PB_EDITION      2     // u16 edition of the block
#define Q9_PB_ERROR        4     // u32 out: error number, 0 = none
#define Q9_PB_PARAM_SIZE   8     // u32 size of the whole block
#define Q9_PB_HEADER_SIZE  12

// ---- parameter blocks: offsets ------------------------------------------------------------------

// Q9_IO_ALIAS
#define Q9_IO_ALIAS_ALIAS_NAME       12    // u32 alias to define
#define Q9_IO_ALIAS_REAL_NAME        16    // u32 path list it stands for
#define Q9_IO_ALIAS_SIZE             20

// Q9_IO_ATTACH
// Explicit Q$Attach modes. Ordinary opens keep their full access mode.
#define Q9_IO_ATTACH_LOOKUP          0x100U
#define Q9_IO_ATTACH_ENSURE          0x200U
#define Q9_IO_ATTACH_NAME            12    // u32 device name
#define Q9_IO_ATTACH_MODE            16    // u16 access mode
#define Q9_IO_ATTACH_DEV             18    // u32 out: device table entry
#define Q9_IO_ATTACH_SIZE            22

// Q9_IO_CHGDIR
#define Q9_IO_CHGDIR_NAME            12    // u32 directory path
#define Q9_IO_CHGDIR_MODE            16    // u16 access mode
#define Q9_IO_CHGDIR_SIZE            18

// Q9_IO_CLOSE
#define Q9_IO_CLOSE_PATH             12    // u32 path number
#define Q9_IO_CLOSE_SIZE             16

// Q9_IO_CREATE
#define Q9_IO_CREATE_NAME            12    // u32 file name
#define Q9_IO_CREATE_MODE            16    // u16 access mode
#define Q9_IO_CREATE_PATH            18    // u32 out: path number
#define Q9_IO_CREATE_PERM            22    // u32 permissions
#define Q9_IO_CREATE_INIT_SIZE       26    // u32 initial size
#define Q9_IO_CREATE_SIZE            30

// Q9_IO_CONFIG
#define Q9_IO_CONFIG_CODE            12    // u32 configuration code
#define Q9_IO_CONFIG_PARAM           16    // u32 parameters of the code
#define Q9_IO_CONFIG_SIZE            20

// Q9_IO_DELETE
#define Q9_IO_DELETE_NAME            12    // u32 file name
#define Q9_IO_DELETE_MODE            16    // u16 access mode
#define Q9_IO_DELETE_SIZE            18

// Q9_IO_DETACH
#define Q9_IO_DETACH_DEV             12    // u32 device table entry
#define Q9_IO_DETACH_SIZE            16

// Q9_IO_DUP
#define Q9_IO_DUP_PATH               12    // u32 path to duplicate
#define Q9_IO_DUP_NEW_PATH           16    // u32 out: new path number
#define Q9_IO_DUP_DUP2_PATH          20    // u32 wanted number (edition 2)
#define Q9_IO_DUP_SIZE               24

// Q9_IO_GETDL
#define Q9_IO_GETDL_DEV              12    // u32 out: first device table entry
#define Q9_IO_GETDL_SIZE             16
// Edition 2 returns a snapshot of one initialized device, without exposing pointers.
#define Q9_IO_GETDL_REPORT           2
#define Q9_IO_GETDL_CURSOR           12    // u32 in/out: start at zero, returns zero at end
#define Q9_IO_GETDL_BUFFER           16    // out: address of struct q9a_device_info
#define Q9_IO_GETDL_REPORT_SIZE      20

// Q9_IO_GETSTAT
#define Q9_IO_GETSTAT_PATH           12    // u32 path number
#define Q9_IO_GETSTAT_CODE           16    // u16 status code
#define Q9_IO_GETSTAT_PARAM          18    // u32 in/out: parameters of the code
#define Q9_IO_GETSTAT_SIZE           22

// Q9_IO_MAKDIR
#define Q9_IO_MAKDIR_NAME            12    // u32 directory name
#define Q9_IO_MAKDIR_MODE            16    // u16 access mode
#define Q9_IO_MAKDIR_PERM            18    // u32 permissions
#define Q9_IO_MAKDIR_INIT_SIZE       22    // u32 initial size
#define Q9_IO_MAKDIR_SIZE            26

// Q9_IO_OPEN
#define Q9_IO_OPEN_NAME              12    // u32 file or device name
#define Q9_IO_OPEN_MODE              16    // u16 access mode
#define Q9_IO_OPEN_PATH              18    // u32 out: path number
#define Q9_IO_OPEN_SIZE              22

// Q9_IO_RDALST
#define Q9_IO_RDALST_BUFFER          12    // u32 buffer for the alias list ("name\0target\0" ...)
#define Q9_IO_RDALST_COUNT           16    // u32 in: size of the buffer; out: bytes of the list
#define Q9_IO_RDALST_SIZE            20

// Q9_IO_READ
#define Q9_IO_READ_PATH              12    // u32 path number
#define Q9_IO_READ_BUFFER            16    // u32 data buffer
#define Q9_IO_READ_COUNT             20    // u32 in/out: byte count
#define Q9_IO_READ_SIZE              24

// Q9_IO_READLN
#define Q9_IO_READLN_PATH            12    // u32 path number
#define Q9_IO_READLN_BUFFER          16    // u32 data buffer
#define Q9_IO_READLN_COUNT           20    // u32 in/out: byte count
#define Q9_IO_READLN_SIZE            24

// Q9_IO_SEEK
#define Q9_IO_SEEK_PATH              12    // u32 path number
#define Q9_IO_SEEK_OFFSET            16    // u32 new file position
#define Q9_IO_SEEK_SIZE              20

// Q9_IO_SETSTAT
#define Q9_IO_SETSTAT_PATH           12    // u32 path number
#define Q9_IO_SETSTAT_CODE           16    // u16 status code
#define Q9_IO_SETSTAT_PARAM          18    // u32 in/out: parameters of the code
#define Q9_IO_SETSTAT_SIZE           22

// Q9_IO_WRITE
#define Q9_IO_WRITE_PATH             12    // u32 path number
#define Q9_IO_WRITE_BUFFER           16    // u32 data buffer
#define Q9_IO_WRITE_COUNT            20    // u32 in/out: byte count
#define Q9_IO_WRITE_SIZE             24

// Q9_IO_WRITLN
#define Q9_IO_WRITLN_PATH            12    // u32 path number
#define Q9_IO_WRITLN_BUFFER          16    // u32 data buffer
#define Q9_IO_WRITLN_COUNT           20    // u32 in/out: byte count
#define Q9_IO_WRITLN_SIZE            24

// Q9_IO_ALLPD
#define Q9_IO_ALLPD_PD_SIZE          12    // u32 size of the path descriptor
#define Q9_IO_ALLPD_PD               16    // u32 out: path descriptor
#define Q9_IO_ALLPD_SIZE             20

// Q9_IO_CIOPROC
#define Q9_IO_CIOPROC_PROC           12    // u32 process ID
#define Q9_IO_CIOPROC_BUFFER         16    // u32 buffer for the copy
#define Q9_IO_CIOPROC_COUNT          20    // u32 bytes wanted
#define Q9_IO_CIOPROC_SIZE           24

// Q9_IO_GETPD
#define Q9_IO_GETPD_PATH             12    // u32 system path number
#define Q9_IO_GETPD_PD               16    // u32 out: path descriptor
#define Q9_IO_GETPD_SIZE             20
// Edition 2: caller supplies a writable snapshot. PATH returns the system
// number or zero at end. Edition 1 remains privileged and returns a pointer.
#define Q9_IO_GETPD_REPORT           2
#define Q9_IO_GETPD_BUFFER           16
#define Q9_IO_GETPD_KIND             20
#define Q9_IO_GETPD_AFTER            24
#define Q9_IO_GETPD_REPORT_SIZE      28

// Q9_IO_GIOPROC
#define Q9_IO_GIOPROC_PROC           12    // u32 process ID
#define Q9_IO_GIOPROC_IOP            16    // u32 out: I/O process descriptor
#define Q9_IO_GIOPROC_SIZE           20

// Q9_IO_IODEL
#define Q9_IO_IODEL_MODULE           12    // u32 module to check
#define Q9_IO_IODEL_SIZE             16

// Q9_IO_IOEXIT
#define Q9_IO_IOEXIT_PROC            12    // u32 ending process
#define Q9_IO_IOEXIT_PATHS           16    // u32 paths to keep; Q9_IOEXIT_KEEP_PATHS = chain
#define Q9_IO_IOEXIT_SIZE            20

// Q9_IO_IOFORK
#define Q9_IO_IOFORK_PARENT          12    // u32 parent process
#define Q9_IO_IOFORK_CHILD           16    // u32 new process
#define Q9_IO_IOFORK_PATHS           20    // u32 number of paths to inherit
#define Q9_IO_IOFORK_SIZE            24

// Q9_IO_RETPD
#define Q9_IO_RETPD_PATH             12    // u32 path number
#define Q9_IO_RETPD_PD_SIZE          16    // u32 size of the path descriptor
#define Q9_IO_RETPD_SIZE             20

// Q9_IO_TRANPN
#define Q9_IO_TRANPN_PROC            12    // u32 process
#define Q9_IO_TRANPN_USER_PATH       16    // u32 local path number
#define Q9_IO_TRANPN_SYS_PATH        20    // u32 out: system path number
#define Q9_IO_TRANPN_SIZE            24

// ---- parameter blocks: structures ---------------------------------------------------------------

#if defined(__clang__) || defined(__GNUC__) || defined(_MSC_VER)
#include <stdint.h>
#include "q9io_32.h"

#pragma pack(push, 2)

// Common header of every service block.
typedef struct {
    uint16_t code;                      // service number
    uint16_t edition;                   // edition of the block
    uint32_t error;                     // out: error number, 0 = none
    uint32_t param_size;                // size of the whole block
} Q9_SvcHeader;

// Q9_IO_ALIAS
typedef struct {
    Q9_SvcHeader hdr;
    const char *alias_name;         // alias to define
    const char *real_name;          // path list it stands for
} Q9_IoAliasBlock;

// Q9_IO_ATTACH
typedef struct {
    Q9_SvcHeader hdr;
    const char *name;               // device name
    uint16_t mode;                  // access mode
    Q9_DevList *dev;                // out: device table entry
} Q9_IoAttachBlock;

// Q9_IO_CHGDIR
typedef struct {
    Q9_SvcHeader hdr;
    const char *name;               // directory path
    uint16_t mode;                  // access mode
} Q9_IoChgDirBlock;

// Q9_IO_CLOSE
typedef struct {
    Q9_SvcHeader hdr;
    Q9_PathId path;                 // path number
} Q9_IoCloseBlock;

// Q9_IO_CREATE
typedef struct {
    Q9_SvcHeader hdr;
    const char *name;               // file name
    uint16_t mode;                  // access mode
    Q9_PathId path;                 // out: path number
    uint32_t perm;                  // permissions
    uint32_t init_size;             // initial size
} Q9_IoCreateBlock;

// Q9_IO_CONFIG
typedef struct {
    Q9_SvcHeader hdr;
    uint32_t code;                  // configuration code
    void *param;                    // parameters of the code
} Q9_IoConfigBlock;

// Q9_IO_DELETE
typedef struct {
    Q9_SvcHeader hdr;
    const char *name;               // file name
    uint16_t mode;                  // access mode
} Q9_IoDeleteBlock;

// Q9_IO_DETACH
typedef struct {
    Q9_SvcHeader hdr;
    Q9_DevList *dev;                // device table entry
} Q9_IoDetachBlock;

// Q9_IO_DUP
typedef struct {
    Q9_SvcHeader hdr;
    Q9_PathId path;                 // path to duplicate
    Q9_PathId new_path;             // out: new path number
    Q9_PathId dup2_path;            // wanted number (edition 2)
} Q9_IoDupBlock;

// Q9_IO_GETDL
typedef struct {
    Q9_SvcHeader hdr;
    Q9_DevList *dev;                // out: first device table entry
} Q9_IoGetDLBlock;

// Q9_IO_GETSTAT
typedef struct {
    Q9_SvcHeader hdr;
    Q9_PathId path;                 // path number
    uint16_t code;                  // status code
    void *param;                    // in/out: parameters of the code
} Q9_IoGetStatBlock;

// Q9_IO_MAKDIR
typedef struct {
    Q9_SvcHeader hdr;
    const char *name;               // directory name
    uint16_t mode;                  // access mode
    uint32_t perm;                  // permissions
    uint32_t init_size;             // initial size
} Q9_IoMakDirBlock;

// Q9_IO_OPEN
typedef struct {
    Q9_SvcHeader hdr;
    const char *name;               // file or device name
    uint16_t mode;                  // access mode
    Q9_PathId path;                 // out: path number
} Q9_IoOpenBlock;

// Q9_IO_RDALST
typedef struct {
    Q9_SvcHeader hdr;
    char *buffer;                   // buffer for the alias list ("name\0target\0" ...)
    uint32_t count;                 // in: size of the buffer; out: bytes of the list
} Q9_IoRdAlstBlock;

// Q9_IO_READ
typedef struct {
    Q9_SvcHeader hdr;
    Q9_PathId path;                 // path number
    void *buffer;                   // data buffer
    uint32_t count;                 // in/out: byte count
} Q9_IoReadBlock;

// Q9_IO_READLN
typedef struct {
    Q9_SvcHeader hdr;
    Q9_PathId path;                 // path number
    void *buffer;                   // data buffer
    uint32_t count;                 // in/out: byte count
} Q9_IoReadLnBlock;

// Q9_IO_SEEK
typedef struct {
    Q9_SvcHeader hdr;
    Q9_PathId path;                 // path number
    uint32_t offset;                // new file position
} Q9_IoSeekBlock;

// Q9_IO_SETSTAT
typedef struct {
    Q9_SvcHeader hdr;
    Q9_PathId path;                 // path number
    uint16_t code;                  // status code
    void *param;                    // in/out: parameters of the code
} Q9_IoSetStatBlock;

// Q9_IO_WRITE
typedef struct {
    Q9_SvcHeader hdr;
    Q9_PathId path;                 // path number
    const void *buffer;             // data buffer
    uint32_t count;                 // in/out: byte count
} Q9_IoWriteBlock;

// Q9_IO_WRITLN
typedef struct {
    Q9_SvcHeader hdr;
    Q9_PathId path;                 // path number
    const void *buffer;             // data buffer
    uint32_t count;                 // in/out: byte count
} Q9_IoWritLnBlock;

// Q9_IO_ALLPD
typedef struct {
    Q9_SvcHeader hdr;
    uint32_t pd_size;               // size of the path descriptor
    Q9_PathCom *pd;                 // out: path descriptor
} Q9_IoAllPDBlock;

// Q9_IO_CIOPROC
typedef struct {
    Q9_SvcHeader hdr;
    Q9_ProcessId proc;              // process ID
    void *buffer;                   // buffer for the copy
    uint32_t count;                 // bytes wanted
} Q9_IoCIOProcBlock;

// Q9_IO_GETPD
typedef struct {
    Q9_SvcHeader hdr;
    Q9_PathId path;                 // system path number
    Q9_PathCom *pd;                 // out: path descriptor
} Q9_IoGetPDBlock;

// Q9_IO_GIOPROC
typedef struct {
    Q9_SvcHeader hdr;
    Q9_ProcessId proc;              // process ID
    Q9_IoProc *iop;                 // out: I/O process descriptor
} Q9_IoGIOProcBlock;

// Q9_IO_IODEL
typedef struct {
    Q9_SvcHeader hdr;
    Q9_ModuleHeader *module;        // module to check
} Q9_IoIODelBlock;

// Q9_IO_IOEXIT
typedef struct {
    Q9_SvcHeader hdr;
    Q9_ProcessId proc;              // ending process
    uint32_t paths;                 // paths to keep; Q9_IOEXIT_KEEP_PATHS = chain
} Q9_IoIOExitBlock;

// Q9_IO_IOFORK
typedef struct {
    Q9_SvcHeader hdr;
    Q9_ProcessId parent;            // parent process
    Q9_ProcessId child;             // new process
    uint32_t paths;                 // number of paths to inherit
} Q9_IoIOForkBlock;

// Q9_IO_RETPD
typedef struct {
    Q9_SvcHeader hdr;
    Q9_PathId path;                 // path number
    uint32_t pd_size;               // size of the path descriptor
} Q9_IoRetPDBlock;

// Q9_IO_TRANPN
typedef struct {
    Q9_SvcHeader hdr;
    Q9_ProcessId proc;              // process
    Q9_PathId user_path;            // local path number
    Q9_PathId sys_path;             // out: system path number
} Q9_IoTranPNBlock;

#pragma pack(pop)

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L && UINTPTR_MAX == UINT32_MAX
#include <stddef.h>
_Static_assert(sizeof(Q9_SvcHeader) == Q9_PB_HEADER_SIZE, "header size");
_Static_assert(offsetof(Q9_IoAliasBlock, alias_name) == Q9_IO_ALIAS_ALIAS_NAME, "Alias.alias_name");
_Static_assert(offsetof(Q9_IoAliasBlock, real_name) == Q9_IO_ALIAS_REAL_NAME, "Alias.real_name");
_Static_assert(sizeof(Q9_IoAliasBlock) == Q9_IO_ALIAS_SIZE, "Alias size");
_Static_assert(offsetof(Q9_IoAttachBlock, name) == Q9_IO_ATTACH_NAME, "Attach.name");
_Static_assert(offsetof(Q9_IoAttachBlock, mode) == Q9_IO_ATTACH_MODE, "Attach.mode");
_Static_assert(offsetof(Q9_IoAttachBlock, dev) == Q9_IO_ATTACH_DEV, "Attach.dev");
_Static_assert(sizeof(Q9_IoAttachBlock) == Q9_IO_ATTACH_SIZE, "Attach size");
_Static_assert(offsetof(Q9_IoChgDirBlock, name) == Q9_IO_CHGDIR_NAME, "ChgDir.name");
_Static_assert(offsetof(Q9_IoChgDirBlock, mode) == Q9_IO_CHGDIR_MODE, "ChgDir.mode");
_Static_assert(sizeof(Q9_IoChgDirBlock) == Q9_IO_CHGDIR_SIZE, "ChgDir size");
_Static_assert(offsetof(Q9_IoCloseBlock, path) == Q9_IO_CLOSE_PATH, "Close.path");
_Static_assert(sizeof(Q9_IoCloseBlock) == Q9_IO_CLOSE_SIZE, "Close size");
_Static_assert(offsetof(Q9_IoCreateBlock, name) == Q9_IO_CREATE_NAME, "Create.name");
_Static_assert(offsetof(Q9_IoCreateBlock, mode) == Q9_IO_CREATE_MODE, "Create.mode");
_Static_assert(offsetof(Q9_IoCreateBlock, path) == Q9_IO_CREATE_PATH, "Create.path");
_Static_assert(offsetof(Q9_IoCreateBlock, perm) == Q9_IO_CREATE_PERM, "Create.perm");
_Static_assert(offsetof(Q9_IoCreateBlock, init_size) == Q9_IO_CREATE_INIT_SIZE, "Create.init_size");
_Static_assert(sizeof(Q9_IoCreateBlock) == Q9_IO_CREATE_SIZE, "Create size");
_Static_assert(offsetof(Q9_IoConfigBlock, code) == Q9_IO_CONFIG_CODE, "Config.code");
_Static_assert(offsetof(Q9_IoConfigBlock, param) == Q9_IO_CONFIG_PARAM, "Config.param");
_Static_assert(sizeof(Q9_IoConfigBlock) == Q9_IO_CONFIG_SIZE, "Config size");
_Static_assert(offsetof(Q9_IoDeleteBlock, name) == Q9_IO_DELETE_NAME, "Delete.name");
_Static_assert(offsetof(Q9_IoDeleteBlock, mode) == Q9_IO_DELETE_MODE, "Delete.mode");
_Static_assert(sizeof(Q9_IoDeleteBlock) == Q9_IO_DELETE_SIZE, "Delete size");
_Static_assert(offsetof(Q9_IoDetachBlock, dev) == Q9_IO_DETACH_DEV, "Detach.dev");
_Static_assert(sizeof(Q9_IoDetachBlock) == Q9_IO_DETACH_SIZE, "Detach size");
_Static_assert(offsetof(Q9_IoDupBlock, path) == Q9_IO_DUP_PATH, "Dup.path");
_Static_assert(offsetof(Q9_IoDupBlock, new_path) == Q9_IO_DUP_NEW_PATH, "Dup.new_path");
_Static_assert(offsetof(Q9_IoDupBlock, dup2_path) == Q9_IO_DUP_DUP2_PATH, "Dup.dup2_path");
_Static_assert(sizeof(Q9_IoDupBlock) == Q9_IO_DUP_SIZE, "Dup size");
_Static_assert(offsetof(Q9_IoGetDLBlock, dev) == Q9_IO_GETDL_DEV, "GetDL.dev");
_Static_assert(sizeof(Q9_IoGetDLBlock) == Q9_IO_GETDL_SIZE, "GetDL size");
_Static_assert(offsetof(Q9_IoGetStatBlock, path) == Q9_IO_GETSTAT_PATH, "GetStat.path");
_Static_assert(offsetof(Q9_IoGetStatBlock, code) == Q9_IO_GETSTAT_CODE, "GetStat.code");
_Static_assert(offsetof(Q9_IoGetStatBlock, param) == Q9_IO_GETSTAT_PARAM, "GetStat.param");
_Static_assert(sizeof(Q9_IoGetStatBlock) == Q9_IO_GETSTAT_SIZE, "GetStat size");
_Static_assert(offsetof(Q9_IoMakDirBlock, name) == Q9_IO_MAKDIR_NAME, "MakDir.name");
_Static_assert(offsetof(Q9_IoMakDirBlock, mode) == Q9_IO_MAKDIR_MODE, "MakDir.mode");
_Static_assert(offsetof(Q9_IoMakDirBlock, perm) == Q9_IO_MAKDIR_PERM, "MakDir.perm");
_Static_assert(offsetof(Q9_IoMakDirBlock, init_size) == Q9_IO_MAKDIR_INIT_SIZE, "MakDir.init_size");
_Static_assert(sizeof(Q9_IoMakDirBlock) == Q9_IO_MAKDIR_SIZE, "MakDir size");
_Static_assert(offsetof(Q9_IoOpenBlock, name) == Q9_IO_OPEN_NAME, "Open.name");
_Static_assert(offsetof(Q9_IoOpenBlock, mode) == Q9_IO_OPEN_MODE, "Open.mode");
_Static_assert(offsetof(Q9_IoOpenBlock, path) == Q9_IO_OPEN_PATH, "Open.path");
_Static_assert(sizeof(Q9_IoOpenBlock) == Q9_IO_OPEN_SIZE, "Open size");
_Static_assert(offsetof(Q9_IoRdAlstBlock, buffer) == Q9_IO_RDALST_BUFFER, "RdAlst.buffer");
_Static_assert(offsetof(Q9_IoRdAlstBlock, count) == Q9_IO_RDALST_COUNT, "RdAlst.count");
_Static_assert(sizeof(Q9_IoRdAlstBlock) == Q9_IO_RDALST_SIZE, "RdAlst size");
_Static_assert(offsetof(Q9_IoReadBlock, path) == Q9_IO_READ_PATH, "Read.path");
_Static_assert(offsetof(Q9_IoReadBlock, buffer) == Q9_IO_READ_BUFFER, "Read.buffer");
_Static_assert(offsetof(Q9_IoReadBlock, count) == Q9_IO_READ_COUNT, "Read.count");
_Static_assert(sizeof(Q9_IoReadBlock) == Q9_IO_READ_SIZE, "Read size");
_Static_assert(offsetof(Q9_IoReadLnBlock, path) == Q9_IO_READLN_PATH, "ReadLn.path");
_Static_assert(offsetof(Q9_IoReadLnBlock, buffer) == Q9_IO_READLN_BUFFER, "ReadLn.buffer");
_Static_assert(offsetof(Q9_IoReadLnBlock, count) == Q9_IO_READLN_COUNT, "ReadLn.count");
_Static_assert(sizeof(Q9_IoReadLnBlock) == Q9_IO_READLN_SIZE, "ReadLn size");
_Static_assert(offsetof(Q9_IoSeekBlock, path) == Q9_IO_SEEK_PATH, "Seek.path");
_Static_assert(offsetof(Q9_IoSeekBlock, offset) == Q9_IO_SEEK_OFFSET, "Seek.offset");
_Static_assert(sizeof(Q9_IoSeekBlock) == Q9_IO_SEEK_SIZE, "Seek size");
_Static_assert(offsetof(Q9_IoSetStatBlock, path) == Q9_IO_SETSTAT_PATH, "SetStat.path");
_Static_assert(offsetof(Q9_IoSetStatBlock, code) == Q9_IO_SETSTAT_CODE, "SetStat.code");
_Static_assert(offsetof(Q9_IoSetStatBlock, param) == Q9_IO_SETSTAT_PARAM, "SetStat.param");
_Static_assert(sizeof(Q9_IoSetStatBlock) == Q9_IO_SETSTAT_SIZE, "SetStat size");
_Static_assert(offsetof(Q9_IoWriteBlock, path) == Q9_IO_WRITE_PATH, "Write.path");
_Static_assert(offsetof(Q9_IoWriteBlock, buffer) == Q9_IO_WRITE_BUFFER, "Write.buffer");
_Static_assert(offsetof(Q9_IoWriteBlock, count) == Q9_IO_WRITE_COUNT, "Write.count");
_Static_assert(sizeof(Q9_IoWriteBlock) == Q9_IO_WRITE_SIZE, "Write size");
_Static_assert(offsetof(Q9_IoWritLnBlock, path) == Q9_IO_WRITLN_PATH, "WritLn.path");
_Static_assert(offsetof(Q9_IoWritLnBlock, buffer) == Q9_IO_WRITLN_BUFFER, "WritLn.buffer");
_Static_assert(offsetof(Q9_IoWritLnBlock, count) == Q9_IO_WRITLN_COUNT, "WritLn.count");
_Static_assert(sizeof(Q9_IoWritLnBlock) == Q9_IO_WRITLN_SIZE, "WritLn size");
_Static_assert(offsetof(Q9_IoAllPDBlock, pd_size) == Q9_IO_ALLPD_PD_SIZE, "AllPD.pd_size");
_Static_assert(offsetof(Q9_IoAllPDBlock, pd) == Q9_IO_ALLPD_PD, "AllPD.pd");
_Static_assert(sizeof(Q9_IoAllPDBlock) == Q9_IO_ALLPD_SIZE, "AllPD size");
_Static_assert(offsetof(Q9_IoCIOProcBlock, proc) == Q9_IO_CIOPROC_PROC, "CIOProc.proc");
_Static_assert(offsetof(Q9_IoCIOProcBlock, buffer) == Q9_IO_CIOPROC_BUFFER, "CIOProc.buffer");
_Static_assert(offsetof(Q9_IoCIOProcBlock, count) == Q9_IO_CIOPROC_COUNT, "CIOProc.count");
_Static_assert(sizeof(Q9_IoCIOProcBlock) == Q9_IO_CIOPROC_SIZE, "CIOProc size");
_Static_assert(offsetof(Q9_IoGetPDBlock, path) == Q9_IO_GETPD_PATH, "GetPD.path");
_Static_assert(offsetof(Q9_IoGetPDBlock, pd) == Q9_IO_GETPD_PD, "GetPD.pd");
_Static_assert(sizeof(Q9_IoGetPDBlock) == Q9_IO_GETPD_SIZE, "GetPD size");
_Static_assert(offsetof(Q9_IoGIOProcBlock, proc) == Q9_IO_GIOPROC_PROC, "GIOProc.proc");
_Static_assert(offsetof(Q9_IoGIOProcBlock, iop) == Q9_IO_GIOPROC_IOP, "GIOProc.iop");
_Static_assert(sizeof(Q9_IoGIOProcBlock) == Q9_IO_GIOPROC_SIZE, "GIOProc size");
_Static_assert(offsetof(Q9_IoIODelBlock, module) == Q9_IO_IODEL_MODULE, "IODel.module");
_Static_assert(sizeof(Q9_IoIODelBlock) == Q9_IO_IODEL_SIZE, "IODel size");
_Static_assert(offsetof(Q9_IoIOExitBlock, proc) == Q9_IO_IOEXIT_PROC, "IOExit.proc");
_Static_assert(offsetof(Q9_IoIOExitBlock, paths) == Q9_IO_IOEXIT_PATHS, "IOExit.paths");
_Static_assert(sizeof(Q9_IoIOExitBlock) == Q9_IO_IOEXIT_SIZE, "IOExit size");
_Static_assert(offsetof(Q9_IoIOForkBlock, parent) == Q9_IO_IOFORK_PARENT, "IOFork.parent");
_Static_assert(offsetof(Q9_IoIOForkBlock, child) == Q9_IO_IOFORK_CHILD, "IOFork.child");
_Static_assert(offsetof(Q9_IoIOForkBlock, paths) == Q9_IO_IOFORK_PATHS, "IOFork.paths");
_Static_assert(sizeof(Q9_IoIOForkBlock) == Q9_IO_IOFORK_SIZE, "IOFork size");
_Static_assert(offsetof(Q9_IoRetPDBlock, path) == Q9_IO_RETPD_PATH, "RetPD.path");
_Static_assert(offsetof(Q9_IoRetPDBlock, pd_size) == Q9_IO_RETPD_PD_SIZE, "RetPD.pd_size");
_Static_assert(sizeof(Q9_IoRetPDBlock) == Q9_IO_RETPD_SIZE, "RetPD size");
_Static_assert(offsetof(Q9_IoTranPNBlock, proc) == Q9_IO_TRANPN_PROC, "TranPN.proc");
_Static_assert(offsetof(Q9_IoTranPNBlock, user_path) == Q9_IO_TRANPN_USER_PATH, "TranPN.user_path");
_Static_assert(offsetof(Q9_IoTranPNBlock, sys_path) == Q9_IO_TRANPN_SYS_PATH, "TranPN.sys_path");
_Static_assert(sizeof(Q9_IoTranPNBlock) == Q9_IO_TRANPN_SIZE, "TranPN size");
#endif
#endif

#endif
