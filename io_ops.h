#ifndef IO_OPS_H
#define IO_OPS_H

#include "coroutine.h"
#include <sys/socket.h>
#include <stdexcept>

// 异步读取 - 尽可能读取数据
ssize_t async_read(int fd, void* buf, size_t count);

// 异步写入 - 写入全部数据
ssize_t async_write(int fd, const void* buf, size_t count);

// 异步接受连接
int async_accept(int sockfd, struct sockaddr* addr, socklen_t* addrlen);

// 异步睡眠 - 挂起当前协程指定毫秒
void async_sleep(uint64_t ms);

// 带超时的异步读取
// 返回: 读取的字节数，超时返回-1并设置errno为ETIMEDOUT
ssize_t async_read_timeout(int fd, void* buf, size_t count, uint64_t timeout_ms);

// 带超时的异步写入
ssize_t async_write_timeout(int fd, const void* buf, size_t count, uint64_t timeout_ms);

// 注册fd事件（内部使用）
void register_fd_event(int fd, uint32_t events);

#endif
