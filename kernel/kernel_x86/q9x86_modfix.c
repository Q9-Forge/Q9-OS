//-------------------------------------------------------------------------------------------------
// File:         q9x86_modfix.c
//
// Description:  Host tool: finalize a raw Q9/x86 module file by setting header field size to the
//               file size and computing the header parity, then verify it with the kernel
//               validator.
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

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Usage: q9x86_modfix <module-file>
// Parameter:    int argc                         number of arguments
//               char **argv                      program name and module file
// Return:       int                              0 on success, 1 on any error.
//-------------------------------------------------------------------------------------------------
int main(int argc, char **argv)
{
    Q9X_ModuleInfo info;
    char name[64];
    uint8_t *image;
    uint16_t parity = 0;
    long size;
    long i;
    FILE *file;

    if (argc != 2) {
        fprintf(stderr, "usage: %s <module-file>\n", argv[0]);
        return 1;
    }

    /* Read the whole file. */
    file = fopen(argv[1], "rb");
    if (file == NULL || fseek(file, 0, SEEK_END) != 0 ||
        (size = ftell(file)) < (long)Q9X_MODULE_HEADER_SIZE) {
        fprintf(stderr, "%s: cannot read or too small\n", argv[1]);
        return 1;
    }
    rewind(file);
    image = (uint8_t *)malloc((size_t)size);
    if (image == NULL || fread(image, 1, (size_t)size, file) != (size_t)size) {
        fprintf(stderr, "%s: read error\n", argv[1]);
        return 1;
    }
    fclose(file);

    /* Patch header field size, then the parity word: complement of the XOR of the
     * other header words (XOR of all 44 words = $FFFF). */
    image[Q9X_MH_SIZE] = (uint8_t)size;
    image[Q9X_MH_SIZE + 1U] = (uint8_t)(size >> 8);
    image[Q9X_MH_SIZE + 2U] = (uint8_t)(size >> 16);
    image[Q9X_MH_SIZE + 3U] = (uint8_t)(size >> 24);
    image[Q9X_MH_PARITY] = 0;
    image[Q9X_MH_PARITY + 1U] = 0;
    for (i = 0; i < (long)Q9X_MODULE_HEADER_SIZE; i += 2)
        parity ^= (uint16_t)(image[i] | ((uint16_t)image[i + 1] << 8));
    parity = (uint16_t)~parity;
    image[Q9X_MH_PARITY] = (uint8_t)parity;
    image[Q9X_MH_PARITY + 1U] = (uint8_t)(parity >> 8);

    if (Q9X_ValidateModule(image, (uint32_t)size, &info) != Q9X_MODULE_OK ||
        Q9X_ModuleName(image, (uint32_t)size, name, sizeof(name))
            != Q9X_MODULE_OK) {
        fprintf(stderr, "%s: not a valid module after fix-up\n", argv[1]);
        return 1;
    }

    file = fopen(argv[1], "wb");
    if (file == NULL || fwrite(image, 1, (size_t)size, file) != (size_t)size ||
        fclose(file) != 0) {
        fprintf(stderr, "%s: write error\n", argv[1]);
        return 1;
    }
    printf("%-10s size %5ld  type %02x/%02x  exec %04x  parity %04x\n",
           name, size, (unsigned)info.type, (unsigned)info.language,
           (unsigned)info.exec_offset, (unsigned)parity);
    free(image);
    return 0;
}
