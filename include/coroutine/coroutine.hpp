#ifndef COROUTINE_COROUTINE_HPP
#define COROUTINE_COROUTINE_HPP

#include "scheduler.hpp"
#include "async_io.hpp"
#include "timer.hpp"
#include "pool.hpp"

namespace coroutine {
    // 版本信息
    constexpr int VERSION_MAJOR = 1;
    constexpr int VERSION_MINOR = 0;
    constexpr int VERSION_PATCH = 0;
    
    // 便捷函数
    inline Scheduler& get_scheduler() {
        return *Scheduler::current();
    }
    
    inline void spawn(std::function<void()> f) {
        get_scheduler().spawn(std::move(f));
    }
    
    inline void run() {
        get_scheduler().event_loop();
    }
}

#endif
