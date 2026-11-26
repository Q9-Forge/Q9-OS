//-------------------------------------------------------------------------------------------------
// File:         q9os.h
//
// Description:  User-state services of the Q9-System for C programs (lib/q9os_68k.a) and the
//               parameter block builder (lib/q9param.c).
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-26| 0.10| Initial version in Q9-OS                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------
//
// Each call returns its result or the negative error number. The prototypes carry no "extern":
// that would select another calling convention than the one of q9os_68k.a.

#ifndef Q9OS_H
#define Q9OS_H

// Access modes
#define Q9_READ         1           // read
#define Q9_WRITE        2           // write
#define Q9_UPDATE       3           // read and write
#define Q9_EXEC         4           // execution directory
#define Q9_DIR          0x80        // directory

// Q9 error numbers
#define Q9_ERR_MNF      221         // module not found
#define Q9_ERR_PNNF     216         // path name not found
#define Q9_ERR_EOF      211         // end of file


long q9_open(char *name, long mode);
long q9_create(char *name, long mode, long attr);
long q9_close(long path);
long q9_dup(long path);
long q9_read(long path, char *buf, long n);
long q9_readln(long path, char *buf, long n);
long q9_write(long path, char *buf, long n);
long q9_writln(long path, char *buf, long n);
long q9_seek(long path, long pos);
long q9_chgdir(char *name, long mode);
long q9_delete(char *name, long mode);
long q9_makdir(char *name, long mode, long attr);
long q9_getopt(long path, char *buf);
long q9_setopt(long path, char *buf);
long q9_suser(long id);
long q9_fork(char *name, char *params, long size, long paths);
long q9_wait(long *status);
long q9_load(char *name, long mode);
long q9_link(char *name, long type);
long q9_unlink(long module);
long q9_sleep(long ticks);
long q9_send(long pid, long sig);
long q9_exit(long status);

// lib/q9param.c: Q$Fork parameter block with argument list and environment
long q9_mkparam(char *buf, long size, char *prog, char *args, char **env, long envc);

#endif
