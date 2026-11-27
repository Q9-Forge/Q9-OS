//-------------------------------------------------------------------------------------------------
// File:         q9ioman_68k.h
//
// Description:  68k adapter of the Q9 I/O manager: service numbers, layout of the 68k service
//               register frame and the decoder/dispatcher that connects a service call of the
//               68k kernel with the CPU-neutral manager.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-24| 0.11| Q$Attach/Q$Detach numbers, more register frame offsets                   | cla
// 26-11-27| 0.12| Q$SGetSt number                                                          | cla
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9IOMAN_68K_H
#define Q9IOMAN_68K_H

#include "q9ioman.h"

// I/O service numbers of the 68k Q9 interface (register ABI, TRAP #0).
#define Q9_IO_ATTACH  0x80U    // Q$Attach
#define Q9_IO_DETACH  0x81U    // Q$Detach
#define Q9_IO_CREATE  0x83U    // Q$Create
#define Q9_IO_OPEN    0x84U    // Q$Open
#define Q9_IO_MAKDIR  0x85U    // Q$MakDir
#define Q9_IO_CHGDIR  0x86U    // Q$ChgDir
#define Q9_IO_DELETE  0x87U    // Q$Delete
#define Q9_IO_SEEK    0x88U    // Q$Seek
#define Q9_IO_READ    0x89U    // Q$Read
#define Q9_IO_WRITE   0x8AU    // Q$Write
#define Q9_IO_READLN  0x8BU    // Q$ReadLn
#define Q9_IO_WRITLN  0x8CU    // Q$WritLn
#define Q9_IO_GETSTT  0x8DU    // Q$GetStt
#define Q9_IO_SETSTT  0x8EU    // Q$SetStt
#define Q9_IO_CLOSE   0x8FU    // Q$Close
#define Q9_IO_SGETST  0x92U    // Q$SGetSt (system path number)

// Byte offsets in the 72-byte service register frame of the 68k kernel (big endian).
#define Q9IOMAN_R_D0   0x00
#define Q9IOMAN_R_D1   0x04
#define Q9IOMAN_R_D2   0x08
#define Q9IOMAN_R_D3   0x0c
#define Q9IOMAN_R_D4   0x10
#define Q9IOMAN_R_D5   0x14
#define Q9IOMAN_R_A0   0x20
#define Q9IOMAN_R_A1   0x24
#define Q9IOMAN_R_A2   0x28
#define Q9IOMAN_R_A3   0x2c
#define Q9IOMAN_R_A4   0x30
#define Q9IOMAN_R_A5   0x34
#define Q9IOMAN_R_A7   0x3c
#define Q9IOMAN_R_SR   0x40
#define Q9IOMAN_R_PC   0x42
#define Q9IOMAN_R_FMT  0x46
#define Q9IOMAN_R_SIZE 0x48

// Kind of a decoded service request.
typedef enum {
    Q9IOMAN_KERNEL_NONE = 0,
    Q9IOMAN_KERNEL_CREATE,
    Q9IOMAN_KERNEL_OPEN,
    Q9IOMAN_KERNEL_MAKDIR,
    Q9IOMAN_KERNEL_CHGDIR,
    Q9IOMAN_KERNEL_DELETE,
    Q9IOMAN_KERNEL_SEEK,
    Q9IOMAN_KERNEL_READ,
    Q9IOMAN_KERNEL_WRITE,
    Q9IOMAN_KERNEL_READ_LINE,
    Q9IOMAN_KERNEL_WRITE_LINE,
    Q9IOMAN_KERNEL_GET_STATUS,
    Q9IOMAN_KERNEL_SET_STATUS,
    Q9IOMAN_KERNEL_CLOSE
} Q9IOMAN_KernelRequestType;

// Arguments of a service request, taken from the register frame.
typedef struct {
    Q9IOMAN_KernelRequestType type;
    Q9IOMAN_u16 path;
    Q9IOMAN_u16 mode;
    Q9IOMAN_u16 selector;
    Q9IOMAN_u16 status_code;
    Q9IOMAN_u32 buffer;
    Q9IOMAN_u32 length;
    Q9IOMAN_u32 position;
} Q9IOMAN_KernelRequest;

// Maps the address of a caller's name to a NUL-terminated string. The platform must check
// the address; the function returns the string and its size including the NUL byte.
typedef Q9IOMAN_Status (*Q9IOMAN_PathAddressFn)(void *context, Q9IOMAN_u32 address,
                                                const char **path,
                                                Q9IOMAN_u32 *bytes_including_nul);

Q9IOMAN_u32 q9ioman_frame_read32(const unsigned char *frame, Q9IOMAN_u16 offset);
void q9ioman_frame_write32(unsigned char *frame, Q9IOMAN_u16 offset, Q9IOMAN_u32 value);
Q9IOMAN_u16 q9ioman_frame_read16(const unsigned char *frame, Q9IOMAN_u16 offset);
void q9ioman_frame_write16(unsigned char *frame, Q9IOMAN_u16 offset, Q9IOMAN_u16 value);
Q9IOMAN_Status q9ioman_68k_decode(Q9IOMAN_u16 callcode, const unsigned char *frame,
                                  Q9IOMAN_KernelRequest *request);
Q9IOMAN_Status q9ioman_68k_dispatch(Q9IOMAN_u16 callcode, Q9IOMAN_Manager *manager,
                                    unsigned char *frame, Q9IOMAN_PathAddressFn resolve_path,
                                    void *address_context);

#endif
