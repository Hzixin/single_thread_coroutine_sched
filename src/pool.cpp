#include "coroutine/pool.hpp"
#include "coroutine/scheduler.hpp"

namespace coroutine {

CoroutinePool::CoroutinePool(Scheduler& scheduler, int size)
    : sched_(scheduler), pool_size_(size) {
    for (int i = 0; i < pool_size_; ++i) {
        sched_.spawn([this]() { worker_routine(); });
    }
}

CoroutinePool::~CoroutinePool() {
    shutdown();
}

void CoroutinePool::add_task(std::function<void()> task) {
    task_queue_.push(std::move(task));
}

size_t CoroutinePool::task_count() const {
    return task_queue_.size();
}

bool CoroutinePool::has_task() const {
    return !task_queue_.empty();
}

bool CoroutinePool::is_stopped() const {
    return stop_.load();
}

void CoroutinePool::shutdown() {
    stop_.store(true);
}

void CoroutinePool::worker_routine() {
    while (!stop_.load()) {
        if (task_queue_.empty()) {
            sched_.yield();
            continue;
        }
        
        std::function<void()> task = std::move(task_queue_.front());
        task_queue_.pop();
        
        if (task) {
            task();
        }
    }
}

// SimpleTaskExecutor
SimpleTaskExecutor::SimpleTaskExecutor(Scheduler& scheduler)
    : sched_(scheduler) {}

void SimpleTaskExecutor::submit(std::function<void()> task) {
    pending_tasks_++;
    sched_.spawn([this, task = std::move(task)]() {
        task();
        pending_tasks_--;
    });
}

int SimpleTaskExecutor::pending_count() const {
    return pending_tasks_.load();
}

bool SimpleTaskExecutor::is_idle() const {
    return pending_tasks_.load() == 0;
}

} // namespace coroutine
