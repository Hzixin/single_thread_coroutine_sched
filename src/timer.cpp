#include "coroutine/timer.hpp"
#include "coroutine/scheduler.hpp"
#include <stdexcept>

namespace coroutine {

void async_sleep(uint64_t ms) {
    Scheduler* sched = Scheduler::current();
    if (!sched) throw std::runtime_error("No scheduler in this thread");
    
    int timer_fd = sched->create_timer(ms, true);
    if (timer_fd == -1) {
        throw std::runtime_error("create_timer failed");
    }
    
    sched->timer_to_coro[timer_fd] = sched->coroutines[sched->current_coro];
    sched->yield();
    
    sched->remove_timer(timer_fd);
}

} // namespace coroutine
