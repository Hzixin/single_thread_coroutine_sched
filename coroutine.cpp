#include "coroutine.h"
#include <iostream>
#include <stdexcept>
#include <cstdio>
#include <sys/timerfd.h>
#include <cstring>

thread_local Scheduler* Scheduler::instance = nullptr;

// Coroutine析构函数
Coroutine::~Coroutine() {
    if (stack) {
        delete[] stack;
        stack = nullptr;
    }
}

Scheduler::Scheduler() {
    epoll_fd = epoll_create1(0);
    if (epoll_fd == -1) {
        throw std::runtime_error("epoll_create1 failed");
    }
    if (instance == nullptr) {
        instance = this;
    }
}

Scheduler::~Scheduler() {
    // 清理所有协程
    for (auto coro : coroutines) {
        delete coro;
    }
    coroutines.clear();
    
    // 清理fdcontext
    for (auto& pair : fd_to_ctx) {
        delete pair.second;
    }
    fd_to_ctx.clear();
    
    // 清理定时器
    for (int timer_fd : active_timers_) {
        close(timer_fd);
    }
    active_timers_.clear();
    
    close(epoll_fd);
}

// 静态函数作为makecontext的入口
static void coroutine_entry(Coroutine* coro) {
    coro->state = Coroutine::EXEC;
    
    try {
        coro->func();
    } catch(...) {
        coro->state = Coroutine::EXCEPT;
    }
    if(coro->state != Coroutine::EXCEPT) {
        coro->state = Coroutine::FINISH;
    }
    // must call swapcontext 
    Scheduler::current()->yield();
}

void Scheduler::spawn(std::function<void()> f) {
    Coroutine* coro = new Coroutine();
    coro->func = f;
    coro->fd = -1;
    coro->state = Coroutine::INIT;
    
    // 动态分配栈
    coro->stack = new char[STACK_SIZE];
    
    getcontext(&coro->ctx);
    coro->ctx.uc_stack.ss_sp = coro->stack;
    coro->ctx.uc_stack.ss_size = STACK_SIZE;
    coro->ctx.uc_link = &main_ctx;
    
    makecontext(&coro->ctx, (void(*)())coroutine_entry, 1, coro);
    coroutines.push_back(coro);
    not_start_coro.push(coro);
}

void Scheduler::yield() {
    if (current_coro >= 0 && current_coro < (int)coroutines.size()) {
        swapcontext(&coroutines[current_coro]->ctx, &main_ctx);
    }
}

void Scheduler::resume(int fd) {
    auto it = fd_to_coro.find(fd);
    if (it != fd_to_coro.end()) {
        Coroutine* coro = it->second;
        // 先清除映射，协程会在需要时重新注册
        fd_to_coro.erase(it);
        
        auto coro_it = std::find(coroutines.begin(), coroutines.end(), coro);
        if (coro_it != coroutines.end()) {
            current_coro = std::distance(coroutines.begin(), coro_it);
            swapcontext(&main_ctx, &coro->ctx);
        }
    }
}

// 创建定时器
int Scheduler::create_timer(uint64_t ms, bool oneshot) {
    int timer_fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK);
    if (timer_fd == -1) {
        return -1;
    }
    
    struct itimerspec its;
    its.it_value.tv_sec = ms / 1000;
    its.it_value.tv_nsec = (ms % 1000) * 1000000;
    
    if (oneshot) {
        its.it_interval.tv_sec = 0;
        its.it_interval.tv_nsec = 0;
    } else {
        its.it_interval.tv_sec = ms / 1000;
        its.it_interval.tv_nsec = (ms % 1000) * 1000000;
    }
    
    if (timerfd_settime(timer_fd, 0, &its, nullptr) == -1) {
        close(timer_fd);
        return -1;
    }
    
    // 添加到epoll
    struct epoll_event ev;
    ev.events = EPOLLIN | EPOLLET;
    ev.data.fd = timer_fd;
    if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, timer_fd, &ev) == -1) {
        close(timer_fd);
        return -1;
    }
    
    active_timers_.insert(timer_fd);
    return timer_fd;
}

void Scheduler::remove_timer(int timer_fd) {
    epoll_ctl(epoll_fd, EPOLL_CTL_DEL, timer_fd, nullptr);
    close(timer_fd);
    active_timers_.erase(timer_fd);
    timer_to_coro.erase(timer_fd);
    timer_callbacks.erase(timer_fd);
}

void Scheduler::handle_timer_event(int timer_fd) {
    // 读取timerfd以清除事件
    uint64_t expirations;
    if (read(timer_fd, &expirations, sizeof(expirations)) < 0) {
        // 读取失败，忽略错误
    }
    
    // 先检查是否有回调
    auto cb_it = timer_callbacks.find(timer_fd);
    if (cb_it != timer_callbacks.end()) {
        cb_it->second();
        return;
    }
    
    // 检查是否唤醒协程
    auto coro_it = timer_to_coro.find(timer_fd);
    if (coro_it != timer_to_coro.end()) {
        Coroutine* coro = coro_it->second;
        auto it = std::find(coroutines.begin(), coroutines.end(), coro);
        if (it != coroutines.end()) {
            current_coro = std::distance(coroutines.begin(), it);
            // 清理定时器映射
            timer_to_coro.erase(timer_fd);
            swapcontext(&main_ctx, &coro->ctx);
        }
    }
}

void Scheduler::cleanup_fd(int fd) {
    // 从epoll中移除
    epoll_ctl(epoll_fd, EPOLL_CTL_DEL, fd, nullptr);
    
    // 清理映射
    fd_to_coro.erase(fd);
    
    // 清理fdcontext
    auto ctx_it = fd_to_ctx.find(fd);
    if (ctx_it != fd_to_ctx.end()) {
        delete ctx_it->second;
        fd_to_ctx.erase(fd);
    }
}

void Scheduler::cleanup_coroutine(Coroutine* coro) {
    if (coro->fd >= 0) {
        cleanup_fd(coro->fd);
    }
}

void Scheduler::event_loop() {
    struct epoll_event events[MAX_EVENTS];
    
    while (!coroutines.empty()) {
        // 清理已完成的协程
        for (auto it = coroutines.begin(); it != coroutines.end(); ) {
            Coroutine* coro = *it;
            if (coro->state == Coroutine::FINISH || coro->state == Coroutine::EXCEPT) {
                cleanup_coroutine(coro);
                delete coro;
                it = coroutines.erase(it);
            } else {
                ++it;
            }
        }
        
        // 处理IO事件
        int n = 0;
        do {
            n = epoll_wait(epoll_fd, events, MAX_EVENTS, EPOLL_TIMEOUT_MS);
            for (int i = 0; i < n; ++i) {
                int fd = events[i].data.fd;
                // 处理定时器fd
                if (timer_to_coro.find(fd) != timer_to_coro.end() ||
                    timer_callbacks.find(fd) != timer_callbacks.end()) {
                    handle_timer_event(fd);
                    continue;
                }
                // 处理普通IO事件
                resume(fd);
            }
        } while (n == MAX_EVENTS);
        
        // 启动未开始的协程
        if (!coroutines.empty()) {
            for (size_t i = 0; i < coroutines.size(); ++i) {
                if (coroutines[i]->state == Coroutine::INIT) {
                    current_coro = i;
                    swapcontext(&main_ctx, &coroutines[current_coro]->ctx);
                }
            }
        }
    }
}

Scheduler* Scheduler::current() {
    return instance;
}
