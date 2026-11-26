//-------------------------------------------------------------------------------------------------
// File:         q9ioman_68k_target.h
//
// Description:  Functions of the 68k module that the assembler entry and the test build use:
//               module start, service dispatcher, resident device table and test services.
// Owner:        cla / afoe
// Version:      0.12
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-26| 0.11| Second init step q9ioman_68k_start                                       | cla
// 26-11-26| 0.12| Device table size from M$DevCnt of the init module                      | cla
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9IOMAN_68K_TARGET_H
#define Q9IOMAN_68K_TARGET_H

#include "q9ioman_68k_devtab.h"

// Device table: M$DevCnt of the init module gives the number of entries; without the module
// or with 0 there, the default of the reference I/O manager applies.
#define Q9IOMAN_TARGET_INIT_DEVCNT  0x36UL  // init module: M$DevCnt (word)
#define Q9IOMAN_TARGET_DEVICES_DEF  32      // entries if the init module names none
#define Q9IOMAN_TARGET_DEV_SIZE     32UL    // bytes per entry (fixed layout, q9ioman_68k_devtab.h)

Q9IOMAN_Status q9ioman_68k_init(void);
int q9ioman_68k_wants_start(void);
Q9IOMAN_Status q9ioman_68k_call(Q9IOMAN_u16 callcode, unsigned char *frame);
Q9IOMAN_DevEntry *q9ioman_68k_devices(void);
Q9IOMAN_u16 q9ioman_68k_device_count(void);
void q9ioman_68k_ioqu_entry(Q9IOMAN_u32 owner);

#ifdef Q9IOMAN_TEST_BACKEND
// Test build only (q9ioman_68k_test.c, q9ioman_68k_testsvc.a): backend "/q9t" whose reads
// return Q9IOMAN_TEST_TEXT, and services $75 (bind), $76 (attach), $77 (detach).
#define Q9IOMAN_TEST_TEXT "q9ioman ok\r"
Q9IOMAN_Status q9ioman_68k_test_init(Q9IOMAN_Manager *manager);
Q9IOMAN_u32 q9ioman_68k_test_install(void);
Q9IOMAN_u32 q9ioman_68k_test_bind(unsigned char *frame);
Q9IOMAN_u32 q9ioman_68k_test_attach(unsigned char *frame);
Q9IOMAN_u32 q9ioman_68k_test_detach(unsigned char *frame);
#endif

#endif
