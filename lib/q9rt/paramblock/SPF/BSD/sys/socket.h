#pragma once
#include "types.h"
#define AF_INET 2
#define SOCK_STREAM 1
#define SOCK_DGRAM 2
#define SOMAXCONN 4
#define MSG_DONTWAIT 1
#define SHUT_WR 1
struct sockaddr { uint16_t sa_family;uint8_t sa_data[14]; };
int socket(int,int,int);
int bind(int,const struct sockaddr *,socklen_t);
int listen(int,int);
int accept(int,struct sockaddr *,socklen_t *);
int connect(int,const struct sockaddr *,socklen_t);
ssize_t send(int,const void *,size_t,int);
ssize_t recv(int,void *,size_t,int);
ssize_t sendto(int,const void *,size_t,int,const struct sockaddr *,socklen_t);
ssize_t recvfrom(int,void *,size_t,int,struct sockaddr *,socklen_t *);
int shutdown(int,int);
