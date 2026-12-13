//-------------------------------------------------------------------------------------------------
// File:         environment_host.c
//
// Description:  Host harness for virt_memory_test.py: normalizes one QEMU virt device tree with
//               the loader's environment.c and prints the usable RAM ranges.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-06| 0.10| Initial version                                                          | cla
//---------+-----+--------------------------------------------------------------------------+------
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "boot_info.h"
#include "platform.h"
extern int q9_boot_environment(struct q9a_boot_environment *,const void *,const struct q9a_boot_info *);

//-------------------------------------------------------------------------------------------------
// Function:     q9a_enable_identity_mmu
// Description:  Stand-in for the loader's MMU setup, which the host never calls.
// Parameter:    const struct q9a_boot_environment *env   normalized boot environment
// Return:       void
//-------------------------------------------------------------------------------------------------
void q9a_enable_identity_mmu(const struct q9a_boot_environment *env) { (void)env; }

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Loads a device tree (or none for "-"), runs q9_boot_environment and prints
//               "context N" followed by one "start end" line per usable range.
// Parameter:    int argc                         argument count, must be 2
//               char **argv                      argv[1] is a DTB path or "-"
// Return:       int                              0 success, 1 invalid map, 2 usage or I/O error
//-------------------------------------------------------------------------------------------------
int main(int argc,char **argv)
{
    static unsigned char tree[Q9A_FIRMWARE_TREE_LIMIT];
    static struct q9a_boot_environment env;
    if(argc!=2) return 2;
    if(strcmp(argv[1],"-")) {
        FILE *file=fopen(argv[1],"rb");
        if(!file) return 2;
        size_t length=fread(tree,1,sizeof(tree),file);
        fclose(file);
        if(!length) return 2;
    }
    static const unsigned char stream[16];
    struct q9a_boot_info info={Q9A_BOOT_FILE_MAGIC,sizeof(stream),(const void *)stream,0};
    if(q9_boot_environment(&env,tree,&info)) { puts("invalid"); return 1; }
    printf("context %d\n",env.firmware_context==tree);
    for(uint64_t i=0;i<q9a_memory_count(&env);i++)
        printf("%#" PRIx64 " %#" PRIx64 "\n",q9a_memory_start(&env,i),q9a_memory_end(&env,i));
    return 0;
}
