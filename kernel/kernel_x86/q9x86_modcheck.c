//-------------------------------------------------------------------------------------------------
// File:         q9x86_modcheck.c
//
// Description:  Host tool: run the kernel's module validator and the initialized-data relocation
//               over module files and print one line per file (an "ident" for loader testing).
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

#include "q9x86_module.h"

#include <stdio.h>
#include <stdlib.h>

#define MAX_DATA_SIZE (64U * 1024U * 1024U)   /* sanity limit for header field data */
#define TEST_LOAD     0x00100000U             /* pretended module address */
#define TEST_DATA     0x00200000U             /* pretended data address */

//-------------------------------------------------------------------------------------------------
// Function:     error_text
// Description:  Text for a validator result.
// Parameter:    enum Q9X_ModuleError error       validator result
// Return:       const char *                     text
//-------------------------------------------------------------------------------------------------
static const char *error_text(enum Q9X_ModuleError error)
{
    static const char *const names[] = {
        "ok", "bad argument", "too small", "bad sync", "bad size",
        "bad name", "bad parity", "bad offset", "bad relocation"
    };

    return names[error];
}

//-------------------------------------------------------------------------------------------------
// Function:     check_file
// Description:  Validate one module file and try to build its data area.
// Parameter:    const char *path                 module file
// Return:       int                              0 when header and relocation are accepted, 1
//                                                otherwise.
//-------------------------------------------------------------------------------------------------
static int check_file(const char *path)
{
    Q9X_ModuleInfo info;
    enum Q9X_ModuleError error;
    char name[40];
    uint8_t *image;
    uint8_t *data;
    long size;
    FILE *file = fopen(path, "rb");

    if (file == NULL || fseek(file, 0, SEEK_END) != 0 ||
        (size = ftell(file)) <= 0) {
        printf("%-12s cannot read\n", path);
        if (file != NULL)
            fclose(file);
        return 1;
    }
    rewind(file);
    image = (uint8_t *)malloc((size_t)size);
    if (image == NULL || fread(image, 1, (size_t)size, file) != (size_t)size) {
        printf("%-12s read error\n", path);
        fclose(file);
        free(image);
        return 1;
    }
    fclose(file);

    /* Step 1: header. */
    error = Q9X_ValidateModule(image, (uint32_t)size, &info);
    if (error != Q9X_MODULE_OK) {
        printf("%-12s header: %s\n", path, error_text(error));
        free(image);
        return 1;
    }
    (void)Q9X_ModuleName(image, (uint32_t)size, name, sizeof(name));
    printf("%-12s size %7u%s ty/la %02x/%02x at/rv %02x/%02x ed %5u "
           "exec %06x data %7u stack %6u idata %06x idref %06x",
           name, (unsigned)info.size,
           (long)info.size == size ? " " : "*",
           (unsigned)info.type, (unsigned)info.language,
           (unsigned)info.attributes, (unsigned)info.revision,
           (unsigned)info.edition, (unsigned)info.exec_offset,
           (unsigned)info.data_size, (unsigned)info.stack_size,
           (unsigned)info.idata_offset, (unsigned)info.idref_offset);

    /* Step 2: static data area with relocation. */
    if (info.data_size > MAX_DATA_SIZE) {
        printf("  reloc: skipped (data too large)\n");
        free(image);
        return 1;
    }
    data = (uint8_t *)malloc(info.data_size != 0U ? info.data_size : 1U);
    if (data == NULL) {
        printf("  reloc: out of memory\n");
        free(image);
        return 1;
    }
    error = Q9X_ApplyRelocations(image, info.size, data, info.data_size,
                                 TEST_LOAD, TEST_DATA);
    printf("  reloc: %s\n", Q9X_ModuleRequiresRelocation(&info)
           ? error_text(error) : "none needed");
    free(data);
    free(image);
    return error == Q9X_MODULE_OK ? 0 : 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Usage: q9x86_modcheck <module-file>... A '*' after the size marks files longer
//               than their first module.
// Parameter:    int argc                         number of arguments
//               char **argv                      program name and module files
// Return:       int                              0 when every file passed, 1 otherwise.
//-------------------------------------------------------------------------------------------------
int main(int argc, char **argv)
{
    int failed = 0;
    int i;

    if (argc < 2) {
        fprintf(stderr, "usage: %s <module-file>...\n", argv[0]);
        return 1;
    }
    for (i = 1; i < argc; ++i)
        failed |= check_file(argv[i]);
    return failed;
}
