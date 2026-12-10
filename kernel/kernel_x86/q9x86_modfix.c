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

#include "q9k_module.h"

#include <stdio.h>
#include <stdlib.h>

static uint32_t crc24_update(const uint8_t *data, size_t size, uint32_t crc)
{
    size_t i;
    for (i = 0; i < size; ++i) {
        unsigned int bit;
        crc ^= (uint32_t)data[i] << 16;
        for (bit = 0; bit < 8; ++bit)
            crc = ((crc << 1) ^ ((crc & 0x00800000U) ? 0x00800063U : 0U)) & 0x00FFFFFFU;
    }
    return crc;
}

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
    uint32_t crc;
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

    /* Modules end with a zero byte followed by the complemented CRC-24. */
    {
        uint8_t *expanded = (uint8_t *)realloc(image, (size_t)size + 4U);
        if (expanded == NULL) {
            fprintf(stderr, "%s: allocation error\n", argv[1]);
            free(image);
            return 1;
        }
        image = expanded;
    }
    image[size] = 0;
    size += 4;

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

    crc = crc24_update(image, (size_t)size - 4U, 0x00FFFFFFU);
    crc = crc24_update(image + size - 4U, 1U, crc) ^ 0x00FFFFFFU;
    image[size - 3] = (uint8_t)(crc >> 16);
    image[size - 2] = (uint8_t)(crc >> 8);
    image[size - 1] = (uint8_t)crc;

    if (Q9X_ValidateModule(image, (uint32_t)size, &info) != Q9X_MODULE_OK ||
        Q9X_ModuleName(image, (uint32_t)size, name, sizeof(name))
            != Q9X_MODULE_OK ||
        crc24_update(image, (size_t)size, 0x00FFFFFFU) != 0x00800FE3U) {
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
