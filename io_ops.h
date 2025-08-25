#ifndef IO_OPS_H
#define IO_OPS_H

#include "coroutine.h"
#include <sys/socket.h>
#include <stdexcept>

ssize_t async_read(int fd, void* buf, size_t count);
ssize_t async_write(int fd, const void* buf, size_t count);
int async_accept(int sockfd, struct sockaddr* addr, socklen_t* addrlen);

#endif
