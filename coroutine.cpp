#include "coroutine.h"
#include <iostream>
#include <stdexcept>

thread_local Scheduler* Scheduler::instance = nullptr;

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
    for (auto coro : coroutines) {
        delete coro;
    }
    close(epoll_fd);
}

// 静态函数作为makecontext的入口
static void coroutine_entry(Coroutine* coro) {
    coro->func();
    coro->is_finished = true;
    Scheduler::current()->yield();
}

void Scheduler::spawn(std::function<void()> f) {
    Coroutine* coro = new Coroutine();
    coro->func = f;
    coro->is_finished = false;
    coro->fd = -1;
    
    getcontext(&coro->ctx);
    coro->ctx.uc_stack.ss_sp = coro->stack;
    coro->ctx.uc_stack.ss_size = STACK_SIZE;
    coro->ctx.uc_link = &main_ctx;
    
    makecontext(&coro->ctx, (void(*)())coroutine_entry, 1, coro);
    coroutines.push_back(coro);
}

void Scheduler::yield() {
    if (current_coro >= 0) {
        swapcontext(&coroutines[current_coro]->ctx, &main_ctx);
    }
}

void Scheduler::resume(int fd) {
    auto it = fd_to_coro.find(fd);
    if (it != fd_to_coro.end()) {
        Coroutine* coro = it->second;
        auto coro_it = std::find(coroutines.begin(), coroutines.end(), coro);
        if (coro_it != coroutines.end()) {
            current_coro = std::distance(coroutines.begin(), coro_it);
            swapcontext(&main_ctx, &coro->ctx);
        }
    }
}

void Scheduler::event_loop() {
    const int MAX_EVENTS = 64;
    struct epoll_event events[MAX_EVENTS];
    
    while (!coroutines.empty()) {
        // 清理已完成的协程
        coroutines.erase(
            std::remove_if(coroutines.begin(), coroutines.end(),
                [](Coroutine* coro) { 
                    if (coro->is_finished) {
                        delete coro;
                        return true;
                    }
                    return false;
                }),
            coroutines.end());
        
        // 处理IO事件
	int n = 0;
	do {
          n = epoll_wait(epoll_fd, events, MAX_EVENTS, 1000);
	  printf("n=%d\n",n);
          for (int i = 0; i < n; ++i) {
              resume(events[i].data.fd);
          }
	} while (n == MAX_EVENTS);
        
        // 执行一个协程时间片
       if (!coroutines.empty()) {
           current_coro = (current_coro + 1) % coroutines.size();
	swapcontext(&main_ctx, &coroutines[current_coro]->ctx);
      }
    }
}

Scheduler* Scheduler::current() {
    return instance;
}
