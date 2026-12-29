#pragma once
#include <wolfssh/ssh.h>

/* The caller owns both keys and the session. No default credentials.
 * authorized_keys is a list of length-prefixed public-key blobs (authorized.h). */
struct q9_ssh_identity {
    const unsigned char *host_der,*authorized_keys;
    unsigned host_size,authorized_size;
};
int q9_path_type(const char *,unsigned);
struct q9_files {
    int (*stat)(const char *,unsigned *);
    int (*open)(const char *,int writing,unsigned *,const char *hashes);
    int (*read)(unsigned offset,byte *,unsigned);
    int (*write)(const byte *,unsigned);
    int (*finish)(int publish);
};
struct q9_upload {
    unsigned char *bytes;
    unsigned capacity;
    const struct q9_files *files;
    int (*commit)(const char *target,const unsigned char *,unsigned);
};
WOLFSSH_CTX *q9_ssh_context(const struct q9_ssh_identity *);
int q9_ssh_session(WOLFSSH *,const struct q9_ssh_identity *,
                   int (*shell)(WOLFSSH *,const char *,const char *),struct q9_upload *);
