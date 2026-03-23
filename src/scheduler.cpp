#include "coroutine/scheduler.hpp"
#include <iostream>
#include <stdexcept>
#include <cstdio>
#include <sys/timerfd.h>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

namespace coroutine {

thread_local Scheduler* Scheduler::instance = nullptr;

Coroutine::Coroutine() : stack(nullptr), state(CoroutineState::INIT), fd(-1) {}

Coroutine::~Coroutine() {
    if (stack) {
        delete[] stack;
        stack = nullptr;
    }
}

Scheduler::Scheduler() {
    if (instance != nullptr) {
        throw std::runtime_error("Scheduler already exists in this thread");
    }
    
    epoll_fd = epoll_create1(0);
    if (epoll_fd == -1) {
        throw std::runtime_error("epoll_create1 failed");
    }
    instance = this;
}

Scheduler::~Scheduler() {
    // 清理所有协程
    for (auto coro : coroutines) {
        if (coro->stack) {
            delete[] coro->stack;
        }
        delete coro;
    }
    coroutines.clear();
    coro_to_index.clear();
    
    // 清理定时器
    for (int timer_fd : active_timers_) {
        close(timer_fd);
    }
    active_timers_.clear();
    
    close(epoll_fd);
    
    // 清除单例指针
    if (instance == this) {
        instance = nullptr;
    }
}

// 静态函数作为makecontext的入口
static void coroutine_entry(Coroutine* coro) {
    coro->state = CoroutineState::EXEC;
    
    try {
        coro->func();
    } catch(...) {
        coro->state = CoroutineState::EXCEPT;
    }
    if(coro->state != CoroutineState::EXCEPT) {
        coro->state = CoroutineState::FINISH;
    }
    Scheduler::current()->yield();
}

void Scheduler::spawn(std::function<void()> f) {
    Coroutine* coro = new Coroutine();
    coro->func = f;
    coro->fd = -1;
    coro->state = CoroutineState::INIT;
    
    // 动态分配栈
    coro->stack = new char[Config::STACK_SIZE];
    
    getcontext(&coro->ctx);
    coro->ctx.uc_stack.ss_sp = coro->stack;
    coro->ctx.uc_stack.ss_size = Config::STACK_SIZE;
    coro->ctx.uc_link = &main_ctx;
    
    makecontext(&coro->ctx, (void(*)())coroutine_entry, 1, coro);
    
    // 添加到向量末尾，并更新索引映射
    size_t idx = coroutines.size();
    coroutines.push_back(coro);
    coro_to_index[coro] = idx;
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
        fd_to_coro.erase(it);
        
        // 使用哈希映射 O(1) 查找协程索引
        auto idx_it = coro_to_index.find(coro);
        if (idx_it != coro_to_index.end()) {
            current_coro = idx_it->second;
            swapcontext(&main_ctx, &coro->ctx);
        }
    }
}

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
    uint64_t expirations;
    if (read(timer_fd, &expirations, sizeof(expirations)) < 0) {
        // 忽略错误
    }
    
    auto cb_it = timer_callbacks.find(timer_fd);
    if (cb_it != timer_callbacks.end()) {
        cb_it->second();
        return;
    }
    
    auto coro_it = timer_to_coro.find(timer_fd);
    if (coro_it != timer_to_coro.end()) {
        Coroutine* coro = coro_it->second;
        // 使用哈希映射 O(1) 查找协程索引
        auto idx_it = coro_to_index.find(coro);
        if (idx_it != coro_to_index.end()) {
            current_coro = idx_it->second;
            timer_to_coro.erase(timer_fd);
            swapcontext(&main_ctx, &coro->ctx);
        }
    }
}

void Scheduler::cleanup_fd(int fd) {
    epoll_ctl(epoll_fd, EPOLL_CTL_DEL, fd, nullptr);
    fd_to_coro.erase(fd);
}

void Scheduler::cleanup_coroutine(Coroutine* coro) {
    if (coro->fd >= 0) {
        cleanup_fd(coro->fd);
    }
}

void Scheduler::event_loop() {
    struct epoll_event events[Config::MAX_EVENTS];
    
    while (!coroutines.empty()) {
        // 清理已完成的协程
        for (auto it = coroutines.begin(); it != coroutines.end(); ) {
            Coroutine* coro = *it;
            if (coro->state == CoroutineState::FINISH || coro->state == CoroutineState::EXCEPT) {
                cleanup_coroutine(coro);
                coro_to_index.erase(coro);  // 从索引映射中移除
                delete coro;
                it = coroutines.erase(it);
            } else {
                ++it;
            }
        }
        
        // 重建索引映射（因为erase可能改变向量元素位置）
        coro_to_index.clear();
        for (size_t i = 0; i < coroutines.size(); ++i) {
            coro_to_index[coroutines[i]] = i;
        }
        
        // 处理IO事件
        int n = 0;
        do {
            n = epoll_wait(epoll_fd, events, Config::MAX_EVENTS, Config::EPOLL_TIMEOUT_MS);
            for (int i = 0; i < n; ++i) {
                int fd = events[i].data.fd;
                if (timer_to_coro.find(fd) != timer_to_coro.end() ||
                    timer_callbacks.find(fd) != timer_callbacks.end()) {
                    handle_timer_event(fd);
                    continue;
                }
                resume(fd);
            }
        } while (n == Config::MAX_EVENTS);
        
        // 启动未开始的协程
        if (!coroutines.empty()) {
            for (size_t i = 0; i < coroutines.size(); ++i) {
                if (coroutines[i]->state == CoroutineState::INIT) {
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

} // namespace coroutine
