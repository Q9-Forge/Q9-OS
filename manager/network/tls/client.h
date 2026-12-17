#pragma once
int tls_start(int fd,const char *host);
int tls_recv(void *buffer,unsigned length);
int tls_send(const void *buffer,unsigned length);
void tls_stop(void);
