//-------------------------------------------------------------------------------------------------
// File:         q9ioman_68k_bind.c
//
// Description:  Device binding: link the descriptor by the device name, read the file manager
//               and driver names from it, link and check those as well. The kernel has
//               already checked header parity and CRC when linking; the field checks use the
//               module's own size. Every failure unlinks in reverse order, so a failed bind
//               leaves all link counts unchanged.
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

#include "q9ioman_68k_bind.h"

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_unbind
// Description:  Gives the links of a binding back (driver, file manager, descriptor) and
//               clears it. Unlinked members are skipped.
// Parameter:    Q9IOMAN_DeviceBinding *binding   binding to release (null is ignored)
// Return:       void
//-------------------------------------------------------------------------------------------------
void q9ioman_68k_unbind(Q9IOMAN_DeviceBinding *binding)
{
    if (binding == 0)
        return;
    if (binding->driver != 0)
        q9ioman_68k_unlink(binding->driver);
    if (binding->manager != 0)
        q9ioman_68k_unlink(binding->manager);
    if (binding->descriptor != 0)
        q9ioman_68k_unlink(binding->descriptor);
    binding->driver = 0;
    binding->manager = 0;
    binding->descriptor = 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9ioman_68k_bind
// Description:  Links descriptor, file manager and driver of a device and decodes them.
//               Names are passed to the kernel as they are; the kernel ends a module name at
//               the first character that cannot be part of a name, so "dd/rest" finds "dd".
// Parameter:    const char *name                 device name
//               Q9IOMAN_DeviceBinding *binding   receives the module addresses
//               Q9IOMAN_DeviceDesc *desc         receives the decoded descriptor
//               Q9IOMAN_ManagerEntries *manager  receives the file manager entries
//               Q9IOMAN_DriverEntries *driver    receives the driver entries
//               Q9IOMAN_u16 *error               receives the Q9 error number, 0 on success
// Return:       Q9IOMAN_Status                   Q9IOMAN_OK, Q9IOMAN_E_NOT_FOUND (link
//                                                failed), Q9IOMAN_E_BAD_MODULE or
//                                                Q9IOMAN_E_INVALID_ARGUMENT
//-------------------------------------------------------------------------------------------------
Q9IOMAN_Status q9ioman_68k_bind(const char *name, Q9IOMAN_DeviceBinding *binding,
                                Q9IOMAN_DeviceDesc *desc, Q9IOMAN_ManagerEntries *manager,
                                Q9IOMAN_DriverEntries *driver, Q9IOMAN_u16 *error)
{
    Q9IOMAN_u32 code;
    Q9IOMAN_Addr module;
    const unsigned char *image;

    if (error == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;
    *error = Q9_ERR_PARAM;
    if (name == 0 || binding == 0 || desc == 0 || manager == 0 || driver == 0)
        return Q9IOMAN_E_INVALID_ARGUMENT;
    binding->descriptor = 0;
    binding->manager = 0;
    binding->driver = 0;

    // Module addresses go through a local: the toolchain cannot take &binding->member.
    module = 0;
    code = q9ioman_68k_link(name, Q9IOMAN_LINK_DESCRIPTOR, &module);
    if (code != 0)
        goto link_failed;
    binding->descriptor = module;
    image = (const unsigned char *)module;
    if (q9ioman_68k_parse_descriptor(image, q9ioman_68k_module_size(image), desc) != Q9IOMAN_OK)
        goto bad_module;

    module = 0;
    code = q9ioman_68k_link((const char *)&image[desc->manager_name_offset],
                            Q9IOMAN_LINK_FILEMANAGER, &module);
    if (code != 0)
        goto link_failed;
    binding->manager = module;
    if (q9ioman_68k_manager_entries((const unsigned char *)module,
                                    q9ioman_68k_module_size((const unsigned char *)module),
                                    manager) != Q9IOMAN_OK)
        goto bad_module;

    module = 0;
    code = q9ioman_68k_link((const char *)&image[desc->driver_name_offset],
                            Q9IOMAN_LINK_DRIVER, &module);
    if (code != 0)
        goto link_failed;
    binding->driver = module;
    if (q9ioman_68k_driver_entries((const unsigned char *)module,
                                   q9ioman_68k_module_size((const unsigned char *)module),
                                   driver) != Q9IOMAN_OK)
        goto bad_module;

    *error = 0;
    return Q9IOMAN_OK;

link_failed:
    q9ioman_68k_unbind(binding);
    *error = (Q9IOMAN_u16)code;
    return Q9IOMAN_E_NOT_FOUND;

bad_module:
    q9ioman_68k_unbind(binding);
    *error = Q9_ERR_BMID;
    return Q9IOMAN_E_BAD_MODULE;
}
