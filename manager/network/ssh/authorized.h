//-------------------------------------------------------------------------------------------------
// File:         authorized.h
//
// Description:  Authorized SSH user keys. /dd/SYS/sshkeys holds one public key per line in the
//               OpenSSH authorized_keys form "type base64 [comment]". The server keeps the decoded
//               blobs as a list of entries, each a 32-bit big-endian length and the blob.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-29| 0.10| Initial version: Ed25519 and ECDSA P-256 keys, several keys per file     | cla
// 26-12-31| 0.11| Host key in /dd/ETC                                                      | cla
//---------+-----+--------------------------------------------------------------------------+------
#pragma once
#include <string.h>

#define Q9_SSH_HOST_FILE    "/dd/ETC/sshhost.der" // private host key
#define Q9_SSH_FORMER_HOST  "/dd/SYS/sshhost.der" // used when the file above is missing
#define Q9_SSH_KEYS_FILE    "/dd/SYS/sshkeys"     // authorized_keys text, preferred
#define Q9_SSH_USER_FILE    "/dd/SYS/sshuser.bin" // single decoded blob, older installations
#define Q9_SSH_KEYS_TEXT    4096U                 // largest sshkeys file read
#define Q9_SSH_KEYS_LIST    2048U                 // decoded list capacity in bytes
#define Q9_SSH_KEY_MAX      512U                  // largest single key blob
#define Q9_SSH_LENGTH       4U                    // size of a list entry's length field

//-------------------------------------------------------------------------------------------------
// Function:     q9_ssh_base64
// Description:  Decode standard base64 with optional padding.
// Parameter:    const char *text                 encoded characters
//               unsigned n                       number of characters
//               unsigned char *out               decoded bytes
//               unsigned capacity                size of out
// Return:       int                              decoded length, -1 on invalid input
//-------------------------------------------------------------------------------------------------
static inline int q9_ssh_base64(const char *text, unsigned n, unsigned char *out, unsigned capacity)
{
    unsigned bits = 0, count = 0, used = 0, pad = 0;
    for (unsigned i = 0; i < n; i++) {
        char c = text[i];
        unsigned v;
        if (c >= 'A' && c <= 'Z') v = (unsigned)(c - 'A');
        else if (c >= 'a' && c <= 'z') v = (unsigned)(c - 'a') + 26;
        else if (c >= '0' && c <= '9') v = (unsigned)(c - '0') + 52;
        else if (c == '+') v = 62;
        else if (c == '/') v = 63;
        else if (c == '=') { pad++; continue; }
        else return -1;
        if (pad) return -1;                      // data after padding
        bits = (bits << 6) | v;
        count += 6;
        if (count >= 8) {
            count -= 8;
            if (used == capacity) return -1;
            out[used++] = (unsigned char)(bits >> count);
        }
    }
    if (pad > 2 || (n % 4 && pad)) return -1;
    return (int)used;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9_ssh_be32
// Description:  Read a 32-bit big-endian value.
// Parameter:    const unsigned char *p           four bytes
// Return:       unsigned                         value
//-------------------------------------------------------------------------------------------------
static inline unsigned q9_ssh_be32(const unsigned char *p)
{
    return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3];
}

//-------------------------------------------------------------------------------------------------
// Function:     q9_ssh_key_add
// Description:  Append one decoded key blob to a key list.
// Parameter:    unsigned char *list              key list
//               unsigned used                    bytes already in the list
//               unsigned capacity                size of list
//               const unsigned char *blob        SSH public-key blob
//               unsigned n                       blob length
// Return:       int                              new list length, -1 if it does not fit
//-------------------------------------------------------------------------------------------------
static inline int q9_ssh_key_add(unsigned char *list, unsigned used, unsigned capacity,
                                 const unsigned char *blob, unsigned n)
{
    if (!n || n > Q9_SSH_KEY_MAX || used > capacity || capacity - used < Q9_SSH_LENGTH + n) return -1;
    list[used] = (unsigned char)(n >> 24);
    list[used + 1] = (unsigned char)(n >> 16);
    list[used + 2] = (unsigned char)(n >> 8);
    list[used + 3] = (unsigned char)n;
    memcpy(list + used + Q9_SSH_LENGTH, blob, n);
    return (int)(used + Q9_SSH_LENGTH + n);
}

//-------------------------------------------------------------------------------------------------
// Function:     q9_ssh_key_next
// Description:  Step through a key list.
// Parameter:    const unsigned char *list        key list
//               unsigned size                    list length
//               unsigned *offset                 position, start with 0
//               const unsigned char **blob       next blob
//               unsigned *n                      its length
// Return:       int                              1 while a key is returned, 0 at the end
//-------------------------------------------------------------------------------------------------
static inline int q9_ssh_key_next(const unsigned char *list, unsigned size, unsigned *offset,
                                  const unsigned char **blob, unsigned *n)
{
    if (*offset > size || size - *offset < Q9_SSH_LENGTH) return 0;
    unsigned length = q9_ssh_be32(list + *offset);
    if (!length || length > size - *offset - Q9_SSH_LENGTH) return 0;
    *blob = list + *offset + Q9_SSH_LENGTH;
    *n = length;
    *offset += Q9_SSH_LENGTH + length;
    return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:     q9_ssh_key_type
// Description:  Check that a blob starts with the given SSH key type and that the type is one
//               the server can verify.
// Parameter:    const unsigned char *blob        SSH public-key blob
//               unsigned n                       blob length
//               const char *type                 type from the text line
//               unsigned type_n                  its length
// Return:       int                              1 if supported and consistent
//-------------------------------------------------------------------------------------------------
static inline int q9_ssh_key_type(const unsigned char *blob, unsigned n, const char *type, unsigned type_n)
{
    static const char ed25519[] = "ssh-ed25519", ecdsa[] = "ecdsa-sha2-nistp256";
    int known = (type_n == sizeof ed25519 - 1 && !memcmp(type, ed25519, type_n)) ||
                (type_n == sizeof ecdsa - 1 && !memcmp(type, ecdsa, type_n));
    return known && n > Q9_SSH_LENGTH + type_n && q9_ssh_be32(blob) == type_n &&
           !memcmp(blob + Q9_SSH_LENGTH, type, type_n);
}

//-------------------------------------------------------------------------------------------------
// Function:     q9_ssh_keys_parse
// Description:  Decode authorized_keys text. Empty lines and lines starting with # are skipped.
//               A line with options, an unsupported type or broken base64 rejects the file, so
//               a typing error never silently removes a key.
// Parameter:    const char *text                 file contents
//               unsigned n                       file length
//               unsigned char *list              decoded key list
//               unsigned capacity                size of list
// Return:       int                              list length, 0 without keys, -1 on errors
//-------------------------------------------------------------------------------------------------
static inline int q9_ssh_keys_parse(const char *text, unsigned n, unsigned char *list, unsigned capacity)
{
    unsigned char blob[Q9_SSH_KEY_MAX];
    int used = 0;
    unsigned i = 0;
    while (i < n) {
        unsigned start = i, end;
        while (i < n && text[i] != '\r' && text[i] != '\n') i++;
        end = i;
        while (i < n && (text[i] == '\r' || text[i] == '\n')) i++;
        while (start < end && (text[start] == ' ' || text[start] == '\t')) start++;
        if (start == end || text[start] == '#') continue;
        unsigned type = start;
        while (start < end && text[start] != ' ' && text[start] != '\t') start++;
        unsigned type_n = start - type;
        while (start < end && (text[start] == ' ' || text[start] == '\t')) start++;
        unsigned data = start;
        while (start < end && text[start] != ' ' && text[start] != '\t') start++;
        int size = q9_ssh_base64(text + data, start - data, blob, sizeof blob);
        if (size <= 0 || !q9_ssh_key_type(blob, (unsigned)size, text + type, type_n)) return -1;
        used = q9_ssh_key_add(list, (unsigned)used, capacity, blob, (unsigned)size);
        if (used < 0) return -1;
    }
    return used;
}
