#pragma once
#include <wolfssh/ssh.h>

/* The caller owns both keys and the session. No default credentials. */
struct q9_ssh_identity {
    const unsigned char *host_der,*authorized_blob;
    unsigned host_size,authorized_size;
};
struct q9_upload {
    unsigned char *bytes;
    unsigned capacity;
    int (*commit)(const char *target,const unsigned char *,unsigned);
};
WOLFSSH_CTX *q9_ssh_context(const struct q9_ssh_identity *);
int q9_ssh_session(WOLFSSH *,const struct q9_ssh_identity *,
                   int (*shell)(WOLFSSH *),struct q9_upload *);
