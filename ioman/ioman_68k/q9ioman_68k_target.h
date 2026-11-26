//-------------------------------------------------------------------------------------------------
// File:         q9ioman_68k_target.h
//
// Description:  Functions of the 68k module that the assembler entry and the test build use:
//               module start, service dispatcher, resident device table and test services.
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
// 26-11-26| 0.11| Second init step q9ioman_68k_start                                       | cla
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9IOMAN_68K_TARGET_H
#define Q9IOMAN_68K_TARGET_H

#include "q9ioman_68k_devtab.h"

#define Q9IOMAN_TARGET_DEVICES 16   // entries of the resident device table

Q9IOMAN_Status q9ioman_68k_init(void);
int q9ioman_68k_wants_start(void);
Q9IOMAN_Status q9ioman_68k_call(Q9IOMAN_u16 callcode, unsigned char *frame);
Q9IOMAN_DevEntry *q9ioman_68k_devices(void);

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
