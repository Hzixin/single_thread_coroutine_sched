#include "coroutine/async_io.hpp"
#include "coroutine/scheduler.hpp"
#include <sys/timerfd.h>
#include <cassert>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include <stdexcept>

namespace coroutine {

// 内部辅助函数：注册或修改fd的epoll事件
void register_fd_event(int fd, uint32_t events) {
    assert(fd >= 0);
    Scheduler* sched = Scheduler::current();
    if (!sched) throw std::runtime_error("No scheduler in this thread");
    
    struct epoll_event ev;
    ev.events = events | EPOLLET;  // 边缘触发
    ev.data.fd = fd;
    
    // 简化：直接使用EPOLL_CTL_MOD，如果失败则用ADD
    if (epoll_ctl(sched->epoll_fd, EPOLL_CTL_MOD, fd, &ev) == -1) {
        if (epoll_ctl(sched->epoll_fd, EPOLL_CTL_ADD, fd, &ev) == -1) {
            throw std::runtime_error("epoll_ctl failed");
        }
    }
    
    // 设置非阻塞
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags == -1 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) == -1) {
        throw std::runtime_error("fcntl failed");
    }
}

// 内部辅助函数：从epoll移除fd
static void unregister_fd_event(int fd) {
    Scheduler* sched = Scheduler::current();
    if (sched) {
        epoll_ctl(sched->epoll_fd, EPOLL_CTL_DEL, fd, nullptr);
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
            continue;  // 边缘触发：继续读取
        }
        
        if (n == 0) break;  // EOF
        
        // n == -1
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            if (total_read > 0) break;
            register_fd_event(fd, EPOLLIN);
            sched->fd_to_coro[fd] = sched->coroutines[sched->current_coro];
            sched->yield();
            continue;
        }
        return -1;  // 其他错误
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
        
        if (n == 0) break;
        
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            register_fd_event(fd, EPOLLOUT);
            sched->fd_to_coro[fd] = sched->coroutines[sched->current_coro];
            sched->yield();
            continue;
        }
        return -1;
    }
    
    return total_written;
}

int async_accept(int sockfd, struct sockaddr* addr, socklen_t* addrlen) {
    Scheduler* sched = Scheduler::current();
    if (!sched) throw std::runtime_error("No scheduler in this thread");
    
    int client_fd;
    while (true) {
        client_fd = accept(sockfd, addr, addrlen);
        
        if (client_fd >= 0) break;
        
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            register_fd_event(sockfd, EPOLLIN);
            sched->fd_to_coro[sockfd] = sched->coroutines[sched->current_coro];
            sched->yield();
            continue;
        }
        return -1;
    }
    
    // 设置非阻塞并检查返回值
    int flags = fcntl(client_fd, F_GETFL, 0);
    if (flags == -1 || fcntl(client_fd, F_SETFL, flags | O_NONBLOCK) == -1) {
        close(client_fd);
        return -1;
    }
    return client_fd;
}

ssize_t async_read_timeout(int fd, void* buf, size_t count, uint64_t timeout_ms) {
    Scheduler* sched = Scheduler::current();
    if (!sched) throw std::runtime_error("No scheduler in this thread");
    
    int timer_fd = sched->create_timer(timeout_ms, true);
    if (timer_fd == -1) return -1;
    
    ssize_t total_read = 0;
    char* ptr = static_cast<char*>(buf);
    bool timed_out = false;
    bool registered = false;  // 标记是否注册了epoll事件
    
    while (total_read < (ssize_t)count) {
        ssize_t n = read(fd, ptr + total_read, count - total_read);
        
        if (n > 0) {
            total_read += n;
            break;
        }
        
        if (n == 0) break;
        
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            if (total_read > 0) break;
            
            register_fd_event(fd, EPOLLIN);
            registered = true;
            sched->fd_to_coro[fd] = sched->coroutines[sched->current_coro];
            sched->timer_to_coro[timer_fd] = sched->coroutines[sched->current_coro];
            
            sched->yield();
            
            if (sched->fd_to_coro.find(fd) != sched->fd_to_coro.end()) {
                timed_out = true;
                sched->fd_to_coro.erase(fd);
                // 超时后从epoll移除fd
                if (registered) {
                    unregister_fd_event(fd);
                    registered = false;
                }
                break;
            }
            sched->timer_to_coro.erase(timer_fd);
            continue;
        }
        break;
    }
    
    // 清理：从epoll移除fd
    if (registered) {
        unregister_fd_event(fd);
    }
    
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
    
    int timer_fd = sched->create_timer(timeout_ms, true);
    if (timer_fd == -1) return -1;
    
    ssize_t total_written = 0;
    const char* ptr = static_cast<const char*>(buf);
    bool timed_out = false;
    bool registered = false;
    
    while (total_written < (ssize_t)count) {
        ssize_t n = write(fd, ptr + total_written, count - total_written);
        
        if (n > 0) {
            total_written += n;
            continue;
        }
        
        if (n == 0) break;
        
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            register_fd_event(fd, EPOLLOUT);
            registered = true;
            sched->fd_to_coro[fd] = sched->coroutines[sched->current_coro];
            sched->timer_to_coro[timer_fd] = sched->coroutines[sched->current_coro];
            
            sched->yield();
            
            if (sched->fd_to_coro.find(fd) != sched->fd_to_coro.end()) {
                timed_out = true;
                sched->fd_to_coro.erase(fd);
                if (registered) {
                    unregister_fd_event(fd);
                    registered = false;
                }
                break;
            }
            sched->timer_to_coro.erase(timer_fd);
            continue;
        }
        break;
    }
    
    // 清理：从epoll移除fd
    if (registered) {
        unregister_fd_event(fd);
    }
    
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

} // namespace coroutine
