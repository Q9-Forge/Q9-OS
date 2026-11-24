//-------------------------------------------------------------------------------------------------
// File:         q9ioman_68k.c
//
// Description:  68k adapter of the Q9 I/O manager. Reads the arguments of an I/O service from
//               the big-endian register frame of the 68k kernel, calls the CPU-neutral
//               manager and writes the results back: on success the output registers and a
//               clear carry, on failure the Q9 error number in D1.w and a set carry.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9ioman_68k.h"

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_frame_read32
// Description:  Reads a big-endian 32-bit value from the register frame.
// Parameter:    const unsigned char *frame       register frame
//               Q9IOMAN_u16 offset               byte offset (Q9IOMAN_R_*)
// Return:       Q9IOMAN_u32                      value, 0 for a null frame
//-------------------------------------------------------------------------------------------------
Q9IOMAN_u32 q9ioman_frame_read32(const unsigned char *frame, Q9IOMAN_u16 offset)
{
    const unsigned char *byte;

    if (frame == 0)
        return 0;
    byte = frame + offset;
    return ((Q9IOMAN_u32)byte[0] << 24) | ((Q9IOMAN_u32)byte[1] << 16) |
           ((Q9IOMAN_u32)byte[2] << 8) | (Q9IOMAN_u32)byte[3];
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_frame_write32
// Description:  Writes a big-endian 32-bit value into the register frame.
// Parameter:    unsigned char *frame             register frame (null is ignored)
//               Q9IOMAN_u16 offset               byte offset (Q9IOMAN_R_*)
//               Q9IOMAN_u32 value                value to store
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void q9ioman_frame_write32(unsigned char *frame, Q9IOMAN_u16 offset, Q9IOMAN_u32 value)
{
    unsigned char *byte;

    if (frame == 0)
        return;
    byte = frame + offset;
    byte[0] = (unsigned char)((value >> 24) & 0xffUL);
    byte[1] = (unsigned char)((value >> 16) & 0xffUL);
    byte[2] = (unsigned char)((value >> 8) & 0xffUL);
    byte[3] = (unsigned char)(value & 0xffUL);
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_frame_read16
// Description:  Reads a big-endian 16-bit value from the register frame.
// Parameter:    const unsigned char *frame       register frame
//               Q9IOMAN_u16 offset               byte offset (Q9IOMAN_R_*, +2 for the low word)
// Return:       Q9IOMAN_u16                      value, 0 for a null frame
//-------------------------------------------------------------------------------------------------
Q9IOMAN_u16 q9ioman_frame_read16(const unsigned char *frame, Q9IOMAN_u16 offset)
{
    const unsigned char *byte;

    if (frame == 0)
        return 0;
    byte = frame + offset;
    return (Q9IOMAN_u16)(((Q9IOMAN_u16)byte[0] << 8) | byte[1]);
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_frame_write16
// Description:  Writes a big-endian 16-bit value into the register frame.
// Parameter:    unsigned char *frame             register frame (null is ignored)
//               Q9IOMAN_u16 offset               byte offset (Q9IOMAN_R_*, +2 for the low word)
//               Q9IOMAN_u16 value                value to store
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void q9ioman_frame_write16(unsigned char *frame, Q9IOMAN_u16 offset, Q9IOMAN_u16 value)
{
    unsigned char *byte;

    if (frame == 0)
        return;
    byte = frame + offset;
    byte[0] = (unsigned char)((value >> 8) & 0xffU);
    byte[1] = (unsigned char)(value & 0xffU);
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_decode
// Description:  Takes the arguments of an I/O service from the register frame. Path number
//               and status code are the low words of D0 and D1, the open mode is the low byte
//               of D0, buffers and names are addressed by A0.
// Parameter:    Q9IOMAN_u16 callcode             service number (Q9_IO_*)
//               const unsigned char *frame       register frame
//               Q9IOMAN_KernelRequest *request   receives the decoded request
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK, Q9IOMAN_E_INVALID_ARGUMENT or
//                                                Q9IOMAN_E_UNSUPPORTED_OPERATION
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_68k_decode(Q9IOMAN_u16 callcode, const unsigned char *frame,
                                  Q9IOMAN_KernelRequest *request)
{
    if (frame == 0 || request == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;

    request->type = Q9IOMAN_KERNEL_NONE;
    request->path = 0;
    request->mode = 0;
    request->selector = 0;
    request->status_code = 0;
    request->buffer = 0;
    request->length = 0;
    request->position = 0;

    // An if chain instead of a switch: QCC does not accept hexadecimal case labels yet.
    if (callcode == Q9_IO_CREATE || callcode == Q9_IO_OPEN) {
        request->type = callcode == Q9_IO_CREATE ? Q9IOMAN_KERNEL_CREATE : Q9IOMAN_KERNEL_OPEN;
        request->mode = (Q9IOMAN_u16)(q9ioman_frame_read32(frame, Q9IOMAN_R_D0) & 0xffUL);
        request->buffer = q9ioman_frame_read32(frame, Q9IOMAN_R_A0);
    } else if (callcode == Q9_IO_MAKDIR || callcode == Q9_IO_DELETE) {
        request->type = callcode == Q9_IO_MAKDIR ? Q9IOMAN_KERNEL_MAKDIR : Q9IOMAN_KERNEL_DELETE;
        request->buffer = q9ioman_frame_read32(frame, Q9IOMAN_R_A0);
    } else if (callcode == Q9_IO_CHGDIR) {
        request->type = Q9IOMAN_KERNEL_CHGDIR;
        request->selector = q9ioman_frame_read16(frame, Q9IOMAN_R_D0 + 2);
        request->buffer = q9ioman_frame_read32(frame, Q9IOMAN_R_A0);
    } else if (callcode == Q9_IO_SEEK) {
        request->type = Q9IOMAN_KERNEL_SEEK;
        request->path = q9ioman_frame_read16(frame, Q9IOMAN_R_D0 + 2);
        request->position = q9ioman_frame_read32(frame, Q9IOMAN_R_D1);
    } else if (callcode == Q9_IO_READ || callcode == Q9_IO_WRITE ||
               callcode == Q9_IO_READLN || callcode == Q9_IO_WRITLN) {
        if (callcode == Q9_IO_READ)
            request->type = Q9IOMAN_KERNEL_READ;
        else if (callcode == Q9_IO_WRITE)
            request->type = Q9IOMAN_KERNEL_WRITE;
        else if (callcode == Q9_IO_READLN)
            request->type = Q9IOMAN_KERNEL_READ_LINE;
        else
            request->type = Q9IOMAN_KERNEL_WRITE_LINE;
        request->path = q9ioman_frame_read16(frame, Q9IOMAN_R_D0 + 2);
        request->length = q9ioman_frame_read32(frame, Q9IOMAN_R_D1);
        request->buffer = q9ioman_frame_read32(frame, Q9IOMAN_R_A0);
    } else if (callcode == Q9_IO_GETSTT || callcode == Q9_IO_SETSTT) {
        request->type = callcode == Q9_IO_GETSTT ? Q9IOMAN_KERNEL_GET_STATUS
                                                 : Q9IOMAN_KERNEL_SET_STATUS;
        request->path = q9ioman_frame_read16(frame, Q9IOMAN_R_D0 + 2);
        request->status_code = q9ioman_frame_read16(frame, Q9IOMAN_R_D1 + 2);
        request->buffer = q9ioman_frame_read32(frame, Q9IOMAN_R_A0);
    } else if (callcode == Q9_IO_CLOSE) {
        request->type = Q9IOMAN_KERNEL_CLOSE;
        request->path = q9ioman_frame_read16(frame, Q9IOMAN_R_D0 + 2);
    } else {
        return Q9IOMAN_E_UNSUPPORTED_OPERATION;
    }
    return Q9IOMAN_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_set_carry
// Description:  Sets or clears the carry bit in the status register of the frame; the caller
//               of the service tests it for an error.
// Parameter:    unsigned char *frame             register frame
//               int set                          1 = set carry, 0 = clear carry
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void q9ioman_68k_set_carry(unsigned char *frame, int set)
{
    Q9IOMAN_u16 status = q9ioman_frame_read16(frame, Q9IOMAN_R_SR);

    if (set)
        status = (Q9IOMAN_u16)(status | 1U);
    else
        status = (Q9IOMAN_u16)(status & 0xfffeU);
    q9ioman_frame_write16(frame, Q9IOMAN_R_SR, status);
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_resolve_name
// Description:  Maps the name address of a request to a string and checks that the name does
//               not wrap the 32-bit address space.
// Parameter:    const Q9IOMAN_KernelRequest *request decoded request (buffer = name address)
//               Q9IOMAN_PathAddressFn resolve_path platform function for the mapping
//               void *address_context            context of resolve_path
//               const char **name                receives the name
//               Q9IOMAN_u32 *name_bytes          receives the size including the NUL byte
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK, Q9IOMAN_E_INVALID_ARGUMENT or the
//                                                error of resolve_path
//-------------------------------------------------------------------------------------------------
static Q9IOMAN_Status q9ioman_68k_resolve_name(const Q9IOMAN_KernelRequest *request,
                                               Q9IOMAN_PathAddressFn resolve_path,
                                               void *address_context, const char **name,
                                               Q9IOMAN_u32 *name_bytes)
{
    Q9IOMAN_Status status;

    *name = 0;
    *name_bytes = 0;
    if (resolve_path == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;
    status = resolve_path(address_context, request->buffer, name, name_bytes);
    if (status != Q9IOMAN_OK)
        return status;
    if (*name == 0 || *name_bytes == 0 || request->buffer > 0xffffffffUL - *name_bytes)
        return Q9IOMAN_E_INVALID_ARGUMENT;
    return Q9IOMAN_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_dispatch
// Description:  Runs one I/O service for the 68k kernel. Open and create return the local path
//               number in D0 and advance A0 past the name; read and write return the byte
//               count in D1. On failure the Q9 error number is stored in D1.w and carry is set.
// Parameter:    Q9IOMAN_u16 callcode             service number (Q9_IO_*)
//               Q9IOMAN_Manager *manager         manager state
//               unsigned char *frame             register frame of the caller (in and out)
//               Q9IOMAN_PathAddressFn resolve_path maps name addresses (open, create, makdir,
//                                                delete); may be 0 for the other services
//               void *address_context            context of resolve_path
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK or the failing manager status
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_68k_dispatch(Q9IOMAN_u16 callcode, Q9IOMAN_Manager *manager,
                                    unsigned char *frame, Q9IOMAN_PathAddressFn resolve_path,
                                    void *address_context)
{
    Q9IOMAN_KernelRequest request;
    Q9IOMAN_Result result;
    Q9IOMAN_Status status;
    Q9IOMAN_u16 path;
    const char *name;
    Q9IOMAN_u32 name_bytes;

    if (frame == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;
    if (manager == 0) {
        status = Q9IOMAN_E_INVALID_ARGUMENT;
        goto failed;
    }
    status = q9ioman_68k_decode(callcode, frame, &request);
    if (status != Q9IOMAN_OK)
        goto failed;

    if (request.type == Q9IOMAN_KERNEL_OPEN || request.type == Q9IOMAN_KERNEL_CREATE) {
        status = q9ioman_68k_resolve_name(&request, resolve_path, address_context,
                                          &name, &name_bytes);
        if (status != Q9IOMAN_OK)
            goto failed;
        if (request.type == Q9IOMAN_KERNEL_CREATE)
            status = q9ioman_create_resolved(manager, name, request.mode, &path);
        else
            status = q9ioman_open_resolved(manager, name, request.mode, &path);
        if (status != Q9IOMAN_OK)
            goto failed;
        q9ioman_frame_write32(frame, Q9IOMAN_R_D0, (Q9IOMAN_u32)path);
        q9ioman_frame_write32(frame, Q9IOMAN_R_A0, request.buffer + name_bytes);
    } else if (request.type == Q9IOMAN_KERNEL_MAKDIR || request.type == Q9IOMAN_KERNEL_DELETE) {
        status = q9ioman_68k_resolve_name(&request, resolve_path, address_context,
                                          &name, &name_bytes);
        if (status != Q9IOMAN_OK)
            goto failed;
        status = q9ioman_name_operation(manager, name,
                                        request.type == Q9IOMAN_KERNEL_MAKDIR
                                            ? Q9IOMAN_OP_MAKE_DIR : Q9IOMAN_OP_DELETE,
                                        &result);
        if (status != Q9IOMAN_OK)
            goto failed;
    } else if (request.type == Q9IOMAN_KERNEL_READ || request.type == Q9IOMAN_KERNEL_WRITE ||
               request.type == Q9IOMAN_KERNEL_READ_LINE ||
               request.type == Q9IOMAN_KERNEL_WRITE_LINE) {
        Q9IOMAN_Operation operation = Q9IOMAN_OP_READ;
        if (request.type == Q9IOMAN_KERNEL_WRITE)
            operation = Q9IOMAN_OP_WRITE;
        else if (request.type == Q9IOMAN_KERNEL_READ_LINE)
            operation = Q9IOMAN_OP_READ_LINE;
        else if (request.type == Q9IOMAN_KERNEL_WRITE_LINE)
            operation = Q9IOMAN_OP_WRITE_LINE;
        // A non-empty buffer must not start at 0 nor wrap the address space.
        if (request.length != 0 &&
            (request.buffer == 0 || request.buffer > 0xffffffffUL - (request.length - 1))) {
            status = Q9IOMAN_E_INVALID_ARGUMENT;
            goto failed;
        }
        status = q9ioman_operate(manager, request.path, operation, request.buffer, 0,
                                 request.length, &result);
        if (status != Q9IOMAN_OK)
            goto failed;
        if (result.transferred > request.length) {
            status = Q9IOMAN_E_INVALID_ARGUMENT;
            goto failed;
        }
        q9ioman_frame_write32(frame, Q9IOMAN_R_D1, result.transferred);
    } else if (request.type == Q9IOMAN_KERNEL_SEEK) {
        status = q9ioman_operate(manager, request.path, Q9IOMAN_OP_SEEK, request.position,
                                 0, 0, &result);
        if (status != Q9IOMAN_OK)
            goto failed;
    } else if (request.type == Q9IOMAN_KERNEL_GET_STATUS ||
               request.type == Q9IOMAN_KERNEL_SET_STATUS) {
        status = q9ioman_operate(manager, request.path,
                                 request.type == Q9IOMAN_KERNEL_GET_STATUS
                                     ? Q9IOMAN_OP_GET_STATUS : Q9IOMAN_OP_SET_STATUS,
                                 request.status_code, request.buffer, 0, &result);
        if (status != Q9IOMAN_OK)
            goto failed;
    } else if (request.type == Q9IOMAN_KERNEL_CLOSE) {
        status = q9ioman_close(manager, request.path);
        if (status != Q9IOMAN_OK)
            goto failed;
    } else {
        // Q$ChgDir is decoded but not handled by a backend yet.
        status = Q9IOMAN_E_UNSUPPORTED_OPERATION;
        goto failed;
    }

    q9ioman_68k_set_carry(frame, 0);
    return Q9IOMAN_OK;

failed:
    q9ioman_frame_write16(frame, Q9IOMAN_R_D1 + 2, q9ioman_status_to_error(status));
    q9ioman_68k_set_carry(frame, 1);
    return status;
}
