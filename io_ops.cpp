#include "io_ops.h"
#include <sys/timerfd.h>
#include <cassert>
#include <errno.h>

// 注册或修改fd的epoll事件
void register_fd_event(int fd, uint32_t events) {
    assert(fd > 0);
    Scheduler* sched = Scheduler::current();
    if (!sched) throw std::runtime_error("No scheduler in this thread");
    
    struct epoll_event ev;
    ev.events = events | EPOLLET;  // 保持边缘触发
    ev.data.fd = fd;
    
    // 检查fd是否已在epoll中，决定使用ADD还是MOD
    if (sched->fd_to_ctx.find(fd) != sched->fd_to_ctx.end()) {
        // 已存在，使用MOD
        if (epoll_ctl(sched->epoll_fd, EPOLL_CTL_MOD, fd, &ev) == -1) {
            throw std::runtime_error("epoll_ctl MOD failed");
        }
    } else {
        // 不存在，使用ADD
        if (epoll_ctl(sched->epoll_fd, EPOLL_CTL_ADD, fd, &ev) == -1) {
            throw std::runtime_error("epoll_ctl ADD failed");
        }
        // 创建fdcontext
        sched->fd_to_ctx[fd] = new Scheduler::fdcontext();
        sched->fd_to_ctx[fd]->fd = fd;
    }
    
    // 设置非阻塞
    int flags = fcntl(fd, F_GETFL, 0);
    if (!(flags & O_NONBLOCK)) {
        fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }
}

ssize_t async_read(int fd, void* buf, size_t count) {
    Scheduler* sched = Scheduler::current();
    if (!sched) throw std::runtime_error("No scheduler in this thread");
    
    ssize_t total_read = 0;
    char* ptr = static_cast<char*>(buf);
    
    while (total_read < (ssize_t)count) {
        ssize_t n = read(fd, ptr + total_read, count - total_read);
        
        if (n > 0) {
            total_read += n;
            // 边缘触发模式：继续读取直到EAGAIN
            continue;
        }
        
        if (n == 0) {
            // EOF
            break;
        }
        
        // n == -1
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            if (total_read > 0) {
                // 已经读取了部分数据，直接返回
                break;
            }
            // 没读到数据，注册EPOLLIN并等待
            register_fd_event(fd, EPOLLIN);
            sched->fd_to_coro[fd] = sched->coroutines[sched->current_coro];
            sched->yield();
            // 被唤醒后继续尝试读取
            continue;
        } else {
            // 其他错误
            return -1;
        }
    }
    
    return total_read;
}

ssize_t async_write(int fd, const void* buf, size_t count) {
    Scheduler* sched = Scheduler::current();
    if (!sched) throw std::runtime_error("No scheduler in this thread");
    
    ssize_t total_written = 0;
    const char* ptr = static_cast<const char*>(buf);
    
    while (total_written < (ssize_t)count) {
        ssize_t n = write(fd, ptr + total_written, count - total_written);
        
        if (n > 0) {
            total_written += n;
            continue;
        }
        
        if (n == 0) {
            // 不应该发生
            break;
        }
        
        // n == -1
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            // 注册EPOLLOUT事件，等待可写
            register_fd_event(fd, EPOLLOUT);
            sched->fd_to_coro[fd] = sched->coroutines[sched->current_coro];
            sched->yield();
            // 被唤醒后继续尝试写入
            continue;
        } else {
            // 其他错误
            return -1;
        }
    }
    
    return total_written;
}

int async_accept(int sockfd, struct sockaddr* addr, socklen_t* addrlen) {
    Scheduler* sched = Scheduler::current();
    if (!sched) throw std::runtime_error("No scheduler in this thread");
    
    int client_fd;
    while (true) {
        client_fd = accept(sockfd, addr, addrlen);
        
        if (client_fd >= 0) {
            // 成功接受连接
            break;
        }
        
        // client_fd == -1
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            // 注册EPOLLIN事件等待连接
            register_fd_event(sockfd, EPOLLIN);
            sched->fd_to_coro[sockfd] = sched->coroutines[sched->current_coro];
            sched->yield();
            continue;
        } else {
            return -1;
        }
    }
    
    // 设置客户端socket为非阻塞
    fcntl(client_fd, F_SETFL, O_NONBLOCK);
    return client_fd;
}

void async_sleep(uint64_t ms) {
    Scheduler* sched = Scheduler::current();
    if (!sched) throw std::runtime_error("No scheduler in this thread");
    
    int timer_fd = sched->create_timer(ms, true);
    if (timer_fd == -1) {
        throw std::runtime_error("create_timer failed");
    }
    
    sched->timer_to_coro[timer_fd] = sched->coroutines[sched->current_coro];
    sched->yield();
    
    // 定时器触发后清理
    sched->remove_timer(timer_fd);
}

ssize_t async_read_timeout(int fd, void* buf, size_t count, uint64_t timeout_ms) {
    Scheduler* sched = Scheduler::current();
    if (!sched) throw std::runtime_error("No scheduler in this thread");
    
    // 创建定时器
    int timer_fd = sched->create_timer(timeout_ms, true);
    if (timer_fd == -1) {
        return -1;
    }
    
    ssize_t total_read = 0;
    char* ptr = static_cast<char*>(buf);
    bool timed_out = false;
    
    while (total_read < (ssize_t)count) {
        ssize_t n = read(fd, ptr + total_read, count - total_read);
        
        if (n > 0) {
            total_read += n;
            break;  // 读取到数据就返回
        }
        
        if (n == 0) {
            // EOF
            break;
        }
        
        // n == -1
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            if (total_read > 0) {
                break;  // 已有数据，直接返回
            }
            
            // 注册IO事件和定时器
            register_fd_event(fd, EPOLLIN);
            sched->fd_to_coro[fd] = sched->coroutines[sched->current_coro];
            sched->timer_to_coro[timer_fd] = sched->coroutines[sched->current_coro];
            
            sched->yield();
            
            // 检查是IO就绪还是超时
            // 如果fd_to_coro中还有这个fd，说明是定时器触发的
            if (sched->fd_to_coro.find(fd) != sched->fd_to_coro.end()) {
                // 定时器触发，超时了
                timed_out = true;
                sched->fd_to_coro.erase(fd);
                break;
            }
            // IO就绪，清除定时器映射
            sched->timer_to_coro.erase(timer_fd);
            continue;
        } else {
            break;  // 其他错误
        }
    }
    
    // 清理定时器
    if (sched->timer_to_coro.find(timer_fd) != sched->timer_to_coro.end()) {
        sched->timer_to_coro.erase(timer_fd);
    }
    sched->remove_timer(timer_fd);
    
    if (timed_out) {
        errno = ETIMEDOUT;
        return -1;
    }
    
    return total_read;
}

ssize_t async_write_timeout(int fd, const void* buf, size_t count, uint64_t timeout_ms) {
    Scheduler* sched = Scheduler::current();
    if (!sched) throw std::runtime_error("No scheduler in this thread");
    
    // 创建定时器
    int timer_fd = sched->create_timer(timeout_ms, true);
    if (timer_fd == -1) {
        return -1;
    }
    
    ssize_t total_written = 0;
    const char* ptr = static_cast<const char*>(buf);
    bool timed_out = false;
    
    while (total_written < (ssize_t)count) {
        ssize_t n = write(fd, ptr + total_written, count - total_written);
        
        if (n > 0) {
            total_written += n;
            continue;
        }
        
        if (n == 0) {
            break;
        }
        
        // n == -1
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            // 注册IO事件和定时器
            register_fd_event(fd, EPOLLOUT);
            sched->fd_to_coro[fd] = sched->coroutines[sched->current_coro];
            sched->timer_to_coro[timer_fd] = sched->coroutines[sched->current_coro];
            
            sched->yield();
            
            // 检查是IO就绪还是超时
            if (sched->fd_to_coro.find(fd) != sched->fd_to_coro.end()) {
                timed_out = true;
                sched->fd_to_coro.erase(fd);
                break;
            }
            sched->timer_to_coro.erase(timer_fd);
            continue;
        } else {
            break;
        }
    }
    
    // 清理定时器
    if (sched->timer_to_coro.find(timer_fd) != sched->timer_to_coro.end()) {
        sched->timer_to_coro.erase(timer_fd);
    }
    sched->remove_timer(timer_fd);
    
    if (timed_out) {
        errno = ETIMEDOUT;
        return -1;
    }
    
    return total_written;
}
