//-------------------------------------------------------------------------------------------------
// File:         q9iod.S
//
// Description:  Test module "q9iod" (user state) for the disk services of the I/O manager on the
//               RAM disk "/r0" (file manager rbf): attach (keeps the RAM disk alive), find it in the
//               device list (Q$GetDL), create and
//               write a file, open it again and read its path options (Q$GetStt with the path
//               option code; value = copied size), read the line back, open it for update (position,
//               read, position, seek back, read, size, truncate to 4 bytes, size), create the same
//               name again: refused with FAM_NOCREATE (E$CEF), without it created again with size
//               0, make a directory, change into it and back to the root,
//               create, open and delete a file by a relative name, delete the first file by a
//               relative name, check that it is gone, detach. Every
//               step is reported on the kernel console with its error number ("q9iod: <step> 00
//               <value>"); the process ends with the error number of the first failing step that
//               must succeed, 0 when all pass.
// Owner:        cla / afoe
// Version:      0.14
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-26| 0.10| Initial version                                                          | cla
// 26-11-26| 0.11| Device list through Q$GetDL                                              | cla
// 26-11-26| 0.12| Path options of a file (rbf needs at least 88 bytes)                     | afoe
// 26-11-26| 0.13| Attach shows 01 for a device table entry instead of its address        | afoe
// 26-11-27| 0.14| Position, seek, size, truncate, second create of an existing name       | afoe
//---------+-----+--------------------------------------------------------------------------+------

#include "q9x86_svcnum.h"
#include "modmac.inc"

/* I/O calls and their packed blocks (Q9/x86). */
#define Q9_IO_ATTACH     150
#define Q9_IO_CHGDIR     151
#define Q9_IO_CLOSE      152
#define Q9_IO_CREATE     153
#define Q9_IO_DELETE     154
#define Q9_IO_DETACH     155
#define Q9_IO_GETDL      147
#define Q9_IO_GETSTAT    157
#define Q9_IO_MAKDIR     158
#define Q9_IO_OPEN       159
#define Q9_IO_READLN     161
#define Q9_IO_SEEK       162
#define Q9_IO_SETSTAT    163
#define Q9_IO_WRITLN     165
#define NAME_NAME    12         /* open, create, makdir, chgdir, delete, attach: u32 name */
#define NAME_MODE    16         /* u16 access mode */
#define OPEN_PATH    18         /* open, create: out u32 path number */
#define OPEN_SIZE    22
#define CREATE_PERM  22         /* create: u32 permissions */
#define CREATE_INIT  26         /* create: u32 initial size */
#define CREATE_SIZE  30
#define MAKDIR_PERM  18         /* makdir: u32 permissions */
#define MAKDIR_INIT  22         /* makdir: u32 initial size */
#define MAKDIR_SIZE  26
#define CHGDIR_SIZE  18
#define DELETE_SIZE  18
#define ATTACH_DEV   18         /* attach: out u32 device table entry */
#define ATTACH_SIZE  22
#define DETACH_DEV   12         /* detach: u32 device table entry */
#define DETACH_SIZE  16
#define GETDL_DEV    12         /* getdl: out u32 first device table entry */
#define GETDL_SIZE   16
#define RW_PATH      12         /* readln, writln: u32 path number */
#define RW_BUF       16         /* u32 buffer */
#define RW_COUNT     20         /* in/out: u32 byte count */
#define RW_SIZE      24
#define STT_PATH     12         /* getstat, setstat: u32 path number */
#define STT_CODE     16         /* u16 status code */
#define STT_PARAM    18         /* u32 parameter block of the code */
#define STT_SIZE     22
#define SEEK_PATH    12         /* seek: u32 path number */
#define SEEK_OFFSET  16         /* u32 new file position */
#define SEEK_SIZE    20
#define SS_PATHOPT   0x00       /* status code: path options */
#define SS_SIZE      0x02       /* status code: file size ({u32 size}) */
#define SS_POS       0x05       /* status code: file position ({u32 position}) */
#define SEEK_TO      4          /* position for the seek step */
#define TRUNC_TO     4          /* size after the truncate step */
#define CLOSE_PATH   12
#define CLOSE_SIZE   16
#define MODE_READ    1          /* access mode: read */
#define MODE_WRITE   2          /* access mode: write */
#define MODE_UPDATE  3          /* read and write */
#define MODE_NOCREATE 0x0400    /* create: refuse an existing file (FAM_NOCREATE); without it
                                   rbf of OS-9000 creates the file again, empty */
#define PERM_RW      0x0303     /* owner and public read and write */
#define PERM_DIR     0x0777     /* directory: read, write and search for owner, group and public */
#define ERR_PNNF     0xd8       /* expected error: path name not found */
#define ERR_CEF      0xda       /* expected error: creating an existing file */

/* Work area on the stack (EDI). */
#define W_BLOCK      0          /* parameter block, 40 bytes */
#define W_PATH       40         /* path of the current step */
#define W_RESULT     44         /* error of the first failing step */
#define W_DEV        48         /* device table entry from Q$Attach */
#define W_STATPB     52         /* sub-block of SS_POS and SS_SIZE: u32 value */
#define W_MSG        64         /* report line, 32 bytes */
#define W_BUF        96         /* read buffer, 64 bytes */
#define W_OPTPB      160        /* option block: u32 size, u32 buffer */
#define W_OPT        168        /* path options, 128 bytes */
#define W_SIZE       296
#define BUF_SIZE     64
/* Buffer for the rbf path options (rbf_path_opts, 88 bytes). rbf rejects a smaller buffer with
   0xB2 (buffer too small) and writes the copied size back into the option block. */
#define OPT_SIZE     128

    Q9X_MODHDR 1, 1, 0x80, 0, 1, 0, 4096

mod_name:
    .asciz "q9iod"
dev_name:
    .asciz "/r0"
file_abs:
    .asciz "/r0/q9file"
dir_abs:
    .asciz "/r0/q9dir"
file_rel:
    .asciz "q9rel"
file_root:
    .asciz "q9file"
txt_line:
    .ascii "q9iod disk line\r"
    .equ TXT_LINE_LEN, . - txt_line
txt_prefix:
    .ascii "q9iod: "
    .equ TXT_PREFIX_LEN, . - txt_prefix
// step names, 8 characters each
st_attach: .ascii "attach  "
st_detach: .ascii "detach  "
st_getdl:  .ascii "getdl   "
st_create: .ascii "create  "
st_writln: .ascii "writln  "
st_close:  .ascii "close   "
st_open:   .ascii "open    "
st_readln: .ascii "readln  "
st_makdir: .ascii "makdir  "
st_chgdir: .ascii "chgdir  "
st_crrel:  .ascii "crrel   "
st_oprel:  .ascii "oprel   "
st_delrel: .ascii "delrel  "
st_chdup:  .ascii "chdroot "
st_delabs: .ascii "delete  "
st_gone:   .ascii "gone    "
st_gsopt:  .ascii "getstat "
st_opupd:  .ascii "openupd "
st_pos:    .ascii "pos     "
st_rdline: .ascii "rdline  "
st_posend: .ascii "posend  "
st_seek:   .ascii "seek    "
st_rdseek: .ascii "rdseek  "
st_size:   .ascii "size    "
st_trunc:  .ascii "truncate"
st_size4:  .ascii "sizetrun"
st_crdup:  .ascii "crdup   "
st_recr:   .ascii "recreate"
st_sizenew:.ascii "sizenew "
hex:     .ascii "0123456789abcdef"

    .balign 4
//-------------------------------------------------------------------------------------------------
// Function:     iocall
// Description:  Issue an I/O call with the block at EDI.
// Parameter:    EAX                              function code
//               EDX                              block size
//               EDI                              parameter block
// Return:       EAX - error code; ECX destroyed
//-------------------------------------------------------------------------------------------------
iocall:
    movw %ax, Q9X_PB_CODE(%edi)
    movw $Q9X_SVC_EDITION, Q9X_PB_EDITION(%edi)
    movl $0, Q9X_PB_ERROR(%edi)
    movl %edx, Q9X_PB_PARAMSIZE(%edi)
    movl %edi, %eax
    movl %edi, %ecx
    int $Q9X_SVC_VECTOR
    movl Q9X_PB_ERROR(%edi), %eax
    ret

//-------------------------------------------------------------------------------------------------
// Function:     report
// Description:  Print "q9iod: <step> <error> <value>" on the kernel console and keep the first
//               error as the exit status.
// Parameter:    EAX                              error number of the step
//               EDX                              offset of the step name from "base"
//               ECX                              value shown after the error (count, path)
//               ESI                              run address of "base"
// Return:       EAX - the error number of the step; other registers except ECX/EDX kept
//-------------------------------------------------------------------------------------------------
report:
    pushl %eax
    pushl %ebx
    pushl %ebp
    movl %eax, %ebp
    cmpl $0, W_RESULT(%edi)
    jne rep_text
    movl %eax, W_RESULT(%edi)
rep_text:
    leal W_MSG(%edi), %ebx
    pushl %ecx
    pushl %esi
    pushl %edi
    leal (txt_prefix - base)(%esi), %esi
    movl %ebx, %edi
    movl $TXT_PREFIX_LEN, %ecx
    rep movsb
    popl %edi
    popl %esi
    movl (%esi, %edx), %eax
    movl %eax, TXT_PREFIX_LEN(%ebx)
    movl 4(%esi, %edx), %eax
    movl %eax, TXT_PREFIX_LEN + 4(%ebx)
    popl %ecx
    leal TXT_PREFIX_LEN + 8(%ebx), %edx
    movl %ebp, %eax
    call hex2
    movb $' ', (%edx)
    incl %edx
    movl %ecx, %eax
    call hex2
    movb $'\n', (%edx)
    incl %edx
    subl %ebx, %edx
    Q9X_SVC Q9_SVC_Q9_CONWRITE, %ebx, %edx, $0, $0
    popl %ebp
    popl %ebx
    popl %eax
    ret

//-------------------------------------------------------------------------------------------------
// Function:     hex2
// Description:  Store the low byte of EAX as two hex digits.
// Parameter:    EAX                              value
//               EDX                              destination, advanced by 2
// Return:       Nothing; EAX destroyed
//-------------------------------------------------------------------------------------------------
hex2:
    pushl %ebx
    movl %eax, %ebx
    shrl $4, %eax
    andl $15, %eax
    movb (hex - base)(%esi, %eax), %al
    movb %al, (%edx)
    movl %ebx, %eax
    andl $15, %eax
    movb (hex - base)(%esi, %eax), %al
    movb %al, 1(%edx)
    addl $2, %edx
    popl %ebx
    ret

//-------------------------------------------------------------------------------------------------
// Function:     name_call
// Description:  A service whose block starts with a name and a mode (open, create, makdir,
//               chgdir, delete, attach); the other fields are cleared.
// Parameter:    EAX                              function code
//               EBX                              offset of the name from "base"
//               ECX                              access mode
//               EDX                              block size
// Return:       EAX - error code
//-------------------------------------------------------------------------------------------------
name_call:
    pushl %eax
    pushl %edx
    movl $0, OPEN_PATH(%edi)
    movl $0, CREATE_PERM(%edi)
    movl $0, CREATE_INIT(%edi)
    leal (%esi, %ebx), %edx
    movl %edx, NAME_NAME(%edi)
    movw %cx, NAME_MODE(%edi)
    popl %edx
    popl %eax
    jmp iocall

//-------------------------------------------------------------------------------------------------
// Function:     rw
// Description:  Read or write a line through the current path.
// Parameter:    EAX                              function code
//               ECX                              buffer
//               EDX                              byte count
// Return:       EAX - error code; the transferred count is at RW_COUNT(%edi)
//-------------------------------------------------------------------------------------------------
rw:
    movl W_PATH(%edi), %ebx
    movl %ebx, RW_PATH(%edi)
    movl %ecx, RW_BUF(%edi)
    movl %edx, RW_COUNT(%edi)
    movl $RW_SIZE, %edx
    jmp iocall

//-------------------------------------------------------------------------------------------------
// Function:     close
// Description:  Close the current path and report it.
// Parameter:    -
// Return:       EAX - error code
//-------------------------------------------------------------------------------------------------
close:
    movl W_PATH(%edi), %ebx
    movl %ebx, CLOSE_PATH(%edi)
    movl $Q9_IO_CLOSE, %eax
    movl $CLOSE_SIZE, %edx
    call iocall
    xorl %ecx, %ecx
    movl $(st_close - base), %edx
    jmp report

//-------------------------------------------------------------------------------------------------
// Function:     mod_entry
// Description:  Process entry: run all steps, report each one and end with the first error.
// Parameter:    EAX                              fork parameter record
//               EBX                              static data
// Return:       Never; ends with Q$Exit.
//-------------------------------------------------------------------------------------------------
mod_entry:
    call base
base:
    popl %esi
    subl $W_SIZE, %esp
    movl %esp, %edi
    movl $0, W_RESULT(%edi)

    // attach and detach the device
    movl $Q9_IO_ATTACH, %eax
    movl $(dev_name - base), %ebx
    movl $MODE_UPDATE, %ecx
    movl $ATTACH_SIZE, %edx
    call name_call
    movl ATTACH_DEV(%edi), %ecx
    movl %ecx, W_DEV(%edi)
    testl %ecx, %ecx                            // shown as 01 when an entry came back (its
    setnz %cl                                   // address differs between I/O managers)
    movzbl %cl, %ecx
    movl $(st_attach - base), %edx
    call report
    testl %eax, %eax
    jz attached
    movl $0, W_DEV(%edi)
attached:

    // the device list holds the attached device (value 01)
    movl $0, GETDL_DEV(%edi)
    movl $Q9_IO_GETDL, %eax
    movl $GETDL_SIZE, %edx
    call iocall
    xorl %ecx, %ecx
    movl GETDL_DEV(%edi), %ebx
    testl %ebx, %ebx
    jz getdl_report
    movl W_DEV(%edi), %edx
dl_walk:
    cmpl %edx, %ebx
    je dl_found
    movl 4(%ebx), %ebx                          // Q9_DevList.next
    testl %ebx, %ebx
    jnz dl_walk
    jmp getdl_report
dl_found:
    movl $1, %ecx
getdl_report:
    movl $(st_getdl - base), %edx
    call report

    // create a file and write a line
    movl $Q9_IO_CREATE, %eax
    movl $(file_abs - base), %ebx
    movl $MODE_WRITE, %ecx
    movl $CREATE_SIZE, %edx
    movl $PERM_RW, CREATE_PERM(%edi)
    call name_call_perm
    movl OPEN_PATH(%edi), %ecx
    movl %ecx, W_PATH(%edi)
    movl $(st_create - base), %edx
    call report
    testl %eax, %eax
    jnz no_detach
    movl $Q9_IO_WRITLN, %eax
    leal (txt_line - base)(%esi), %ecx
    movl $TXT_LINE_LEN, %edx
    call rw
    movl RW_COUNT(%edi), %ecx
    movl $(st_writln - base), %edx
    call report
    call close

    // open it again and read the line back
    movl $Q9_IO_OPEN, %eax
    movl $(file_abs - base), %ebx
    movl $MODE_READ, %ecx
    movl $OPEN_SIZE, %edx
    call name_call
    movl OPEN_PATH(%edi), %ecx
    movl %ecx, W_PATH(%edi)
    movl $(st_open - base), %edx
    call report
    testl %eax, %eax
    jnz no_read
    // path options of the file
    movl $OPT_SIZE, W_OPTPB(%edi)
    leal W_OPT(%edi), %edx
    movl %edx, W_OPTPB + 4(%edi)
    movl W_PATH(%edi), %edx
    movl %edx, STT_PATH(%edi)
    movw $SS_PATHOPT, STT_CODE(%edi)
    leal W_OPTPB(%edi), %edx
    movl %edx, STT_PARAM(%edi)
    movl $Q9_IO_GETSTAT, %eax
    movl $STT_SIZE, %edx
    call iocall
    movl W_OPTPB(%edi), %ecx
    movl $(st_gsopt - base), %edx
    call report
    movl $Q9_IO_READLN, %eax
    leal W_BUF(%edi), %ecx
    movl $BUF_SIZE, %edx
    call rw
    movl RW_COUNT(%edi), %ecx
    movl $(st_readln - base), %edx
    call report
    call close
no_read:

    // open it for update: position, read, seek back, read again, size, truncate
    movl $Q9_IO_OPEN, %eax
    movl $(file_abs - base), %ebx
    movl $MODE_UPDATE, %ecx
    movl $OPEN_SIZE, %edx
    call name_call
    movl OPEN_PATH(%edi), %ecx
    movl %ecx, W_PATH(%edi)
    movl $(st_opupd - base), %edx
    call report
    testl %eax, %eax
    jnz no_update
    movl $(st_pos - base), %edx
    call get_pos
    movl $Q9_IO_READLN, %eax
    leal W_BUF(%edi), %ecx
    movl $BUF_SIZE, %edx
    call rw
    movl RW_COUNT(%edi), %ecx
    movl $(st_rdline - base), %edx
    call report
    movl $(st_posend - base), %edx
    call get_pos
    movl W_PATH(%edi), %edx
    movl %edx, SEEK_PATH(%edi)
    movl $SEEK_TO, SEEK_OFFSET(%edi)
    movl $Q9_IO_SEEK, %eax
    movl $SEEK_SIZE, %edx
    call iocall
    xorl %ecx, %ecx
    movl $(st_seek - base), %edx
    call report
    movl $Q9_IO_READLN, %eax
    leal W_BUF(%edi), %ecx
    movl $BUF_SIZE, %edx
    call rw
    movl RW_COUNT(%edi), %ecx
    movl $(st_rdseek - base), %edx
    call report
    movl $Q9_IO_GETSTAT, %eax
    movl $SS_SIZE, %ebx
    movl $0, W_STATPB(%edi)
    call status
    movl W_STATPB(%edi), %ecx
    movl $(st_size - base), %edx
    call report
    movl $Q9_IO_SETSTAT, %eax
    movl $SS_SIZE, %ebx
    movl $TRUNC_TO, W_STATPB(%edi)
    call status
    xorl %ecx, %ecx
    movl $(st_trunc - base), %edx
    call report
    movl $Q9_IO_GETSTAT, %eax
    movl $SS_SIZE, %ebx
    movl $0, W_STATPB(%edi)
    call status
    movl W_STATPB(%edi), %ecx
    movl $(st_size4 - base), %edx
    call report
    call close
no_update:

    // create of the existing name: refused with FAM_NOCREATE (E$CEF, shown as value) ...
    movl $Q9_IO_CREATE, %eax
    movl $(file_abs - base), %ebx
    movl $(MODE_WRITE | MODE_NOCREATE), %ecx
    movl $CREATE_SIZE, %edx
    movl $PERM_RW, CREATE_PERM(%edi)
    call name_call_perm
    testl %eax, %eax
    jnz crdup_refused
    movl OPEN_PATH(%edi), %ecx                  // created anyway: close the path again
    movl %ecx, W_PATH(%edi)
    call close
    xorl %eax, %eax
crdup_refused:
    movl %eax, %ecx
    xorl %eax, %eax
    cmpl $ERR_CEF, %ecx
    je crdup_ok
    movl $1, %eax
crdup_ok:
    movl $(st_crdup - base), %edx
    call report
    // ... without it the file is created again, empty
    movl $Q9_IO_CREATE, %eax
    movl $(file_abs - base), %ebx
    movl $MODE_UPDATE, %ecx
    movl $CREATE_SIZE, %edx
    movl $PERM_RW, CREATE_PERM(%edi)
    call name_call_perm
    xorl %ecx, %ecx
    movl $(st_recr - base), %edx
    call report
    testl %eax, %eax
    jnz no_recreate
    movl OPEN_PATH(%edi), %ecx
    movl %ecx, W_PATH(%edi)
    movl $Q9_IO_GETSTAT, %eax
    movl $SS_SIZE, %ebx
    movl $0xFF, W_STATPB(%edi)
    call status
    movl W_STATPB(%edi), %ecx
    movl $(st_sizenew - base), %edx
    call report
    call close
no_recreate:

    // make a directory and change into it
    leal (dir_abs - base)(%esi), %edx
    movl %edx, NAME_NAME(%edi)
    movw $MODE_UPDATE, NAME_MODE(%edi)
    movl $PERM_RW, MAKDIR_PERM(%edi)
    movl $0, MAKDIR_INIT(%edi)
    movl $Q9_IO_MAKDIR, %eax
    movl $MAKDIR_SIZE, %edx
    call iocall
    xorl %ecx, %ecx
    movl $(st_makdir - base), %edx
    call report
    movl $Q9_IO_CHGDIR, %eax
    movl $(dir_abs - base), %ebx
    movl $MODE_UPDATE, %ecx
    movl $CHGDIR_SIZE, %edx
    call name_call
    xorl %ecx, %ecx
    movl $(st_chgdir - base), %edx
    call report

    // back to the root of the device
    movl $Q9_IO_CHGDIR, %eax
    movl $(dev_name - base), %ebx
    movl $MODE_UPDATE, %ecx
    movl $CHGDIR_SIZE, %edx
    call name_call
    xorl %ecx, %ecx
    movl $(st_chdup - base), %edx
    call report
    // relative name: create, open, delete
    movl $Q9_IO_CREATE, %eax
    movl $(file_rel - base), %ebx
    movl $MODE_WRITE, %ecx
    movl $CREATE_SIZE, %edx
    movl $PERM_RW, CREATE_PERM(%edi)
    call name_call_perm
    movl OPEN_PATH(%edi), %ecx
    movl %ecx, W_PATH(%edi)
    movl $(st_crrel - base), %edx
    call report
    testl %eax, %eax
    jnz no_rel
    call close
    movl $Q9_IO_OPEN, %eax
    movl $(file_rel - base), %ebx
    movl $MODE_READ, %ecx
    movl $OPEN_SIZE, %edx
    call name_call
    movl OPEN_PATH(%edi), %ecx
    movl %ecx, W_PATH(%edi)
    movl $(st_oprel - base), %edx
    call report
    testl %eax, %eax
    jnz no_rel
    call close
no_rel:
    movl $Q9_IO_DELETE, %eax
    movl $(file_rel - base), %ebx
    movl $MODE_WRITE, %ecx
    movl $DELETE_SIZE, %edx
    call name_call
    xorl %ecx, %ecx
    movl $(st_delrel - base), %edx
    call report

    // delete the first file by a relative name, check that it is gone
    movl $Q9_IO_DELETE, %eax
    movl $(file_root - base), %ebx
    movl $MODE_WRITE, %ecx
    movl $DELETE_SIZE, %edx
    call name_call
    xorl %ecx, %ecx
    movl $(st_delabs - base), %edx
    call report
    movl $Q9_IO_OPEN, %eax
    movl $(file_abs - base), %ebx
    movl $MODE_READ, %ecx
    movl $OPEN_SIZE, %edx
    call name_call
    movl %eax, %ecx                             // shown as value; not counted as failure
    xorl %eax, %eax
    cmpl $ERR_PNNF, %ecx
    je gone_ok
    movl $1, %eax
gone_ok:
    movl $(st_gone - base), %edx
    call report

    // detach the device again (it stayed attached so that the RAM disk keeps its files)
    movl W_DEV(%edi), %ecx
    testl %ecx, %ecx
    jz no_detach
    movl %ecx, DETACH_DEV(%edi)
    movl $Q9_IO_DETACH, %eax
    movl $DETACH_SIZE, %edx
    call iocall
    xorl %ecx, %ecx
    movl $(st_detach - base), %edx
    call report
no_detach:
done:
    movl W_RESULT(%edi), %ebx
    Q9X_EXIT %ebx

//-------------------------------------------------------------------------------------------------
// Function:     name_call_perm
// Description:  Like name_call, but keeps the permissions already stored at CREATE_PERM.
// Parameter:    as name_call
// Return:       EAX - error code
//-------------------------------------------------------------------------------------------------
name_call_perm:
    pushl %eax
    pushl %edx
    movl $0, OPEN_PATH(%edi)
    movl $0, CREATE_INIT(%edi)
    leal (%esi, %ebx), %edx
    movl %edx, NAME_NAME(%edi)
    movw %cx, NAME_MODE(%edi)
    popl %edx
    popl %eax
    jmp iocall

//-------------------------------------------------------------------------------------------------
// Function:     status
// Description:  Q$GetStt or Q$SetStt on the current path; the parameter of the code is the u32
//               sub-block at W_STATPB.
// Parameter:    EAX                              function code (Q9_IO_GETSTAT or Q9_IO_SETSTAT)
//               EBX                              status code
// Return:       EAX - error code; the sub-block value at W_STATPB(%edi)
//-------------------------------------------------------------------------------------------------
status:
    movl W_PATH(%edi), %edx
    movl %edx, STT_PATH(%edi)
    movw %bx, STT_CODE(%edi)
    leal W_STATPB(%edi), %edx
    movl %edx, STT_PARAM(%edi)
    movl $STT_SIZE, %edx
    jmp iocall

//-------------------------------------------------------------------------------------------------
// Function:     get_pos
// Description:  Report the file position of the current path (Q$GetStt SS_POS).
// Parameter:    EDX                              offset of the step name from "base"
// Return:       EAX - error code
//-------------------------------------------------------------------------------------------------
get_pos:
    pushl %edx
    movl $Q9_IO_GETSTAT, %eax
    movl $SS_POS, %ebx
    movl $0xFF, W_STATPB(%edi)
    call status
    movl W_STATPB(%edi), %ecx
    popl %edx
    jmp report

mod_end:
