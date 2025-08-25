#include "coroutine.h"
#include <sys/socket.h>
#include <errno.h>
#include <stdexcept>
#include <cassert>

static void register_fd(int fd) {
    assert(fd > 0);
    Scheduler* sched = Scheduler::current();
    if (!sched) throw std::runtime_error("No scheduler in this thread");
    
    struct epoll_event ev;
    ev.events = EPOLLIN | EPOLLET;
    ev.data.fd = fd;
    if (epoll_ctl(sched->epoll_fd, EPOLL_CTL_ADD, fd, &ev) == -1) {
        throw std::runtime_error("epoll_ctl failed");
    }
    fcntl(fd, F_SETFL, O_NONBLOCK);
}

ssize_t async_read(int fd, void* buf, size_t count) {
    Scheduler* sched = Scheduler::current();
    if (!sched) throw std::runtime_error("No scheduler in this thread");
    
    ssize_t n;
    while ((n = read(fd, buf, count)) == -1) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
	    register_fd(fd);
            sched->fd_to_coro[fd] = sched->coroutines[sched->current_coro];
            sched->yield();
        } else {
            return -1;
        }
    }
    return n;
}

ssize_t async_write(int fd, const void* buf, size_t count) {
    Scheduler* sched = Scheduler::current();
    if (!sched) throw std::runtime_error("No scheduler in this thread");
    
    ssize_t n;
    while ((n = write(fd, buf, count)) == -1) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            sched->fd_to_coro[fd] = sched->coroutines[sched->current_coro];
            sched->yield();
        } else {
            return -1;
        }
    }
    return n;
}

int async_accept(int sockfd, struct sockaddr* addr, socklen_t* addrlen) {
    Scheduler* sched = Scheduler::current();
    if (!sched) throw std::runtime_error("No scheduler in this thread");
    
    int client_fd;
    while ((client_fd = accept(sockfd, addr, addrlen)) == -1) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
	    if (sched->fd_to_coro.find(sockfd) == sched->fd_to_coro.end()) {
	    	register_fd(sockfd);
                sched->fd_to_coro[sockfd] = sched->coroutines[sched->current_coro];
	    }
            sched->yield();
        } else {
            return -1;
        }
    }
     
    sched->fd_to_coro[client_fd] = sched->coroutines[sched->current_coro];
    fcntl(client_fd, F_SETFL, O_NONBLOCK);
    return client_fd;
}
