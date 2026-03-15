#ifndef COROUTINEPOOL_H
#define COROUTINEPOOL_H

#include <queue>
#include <functional>
#include "coroutine.h"

// 协程池 - 适配单线程协程环境
// 不使用mutex和condition_variable，而是使用协程友好的等待机制
class CoroutinePool {
private:
    std::queue<std::function<void()>> task_queue;
    Scheduler& sched;
    int pool_size_;
    bool stop_ = false;

public:
    CoroutinePool(Scheduler& scheduler, int size = 10) 
        : sched(scheduler), pool_size_(size) {
        // 初始化工作协程
        for (int i = 0; i < pool_size_; ++i) {
            sched.spawn([this]() { worker_routine(); });
        }
    }

    ~CoroutinePool() {
        stop_ = true;
    }

    void add_task(std::function<void()> task) {
        task_queue.push(std::move(task));
    }
    
    bool has_task() const {
        return !task_queue.empty();
    }
    
    bool is_stopped() const {
        return stop_;
    }

private:
    void worker_routine() {
        while (!stop_) {
            if (task_queue.empty()) {
                // 没有任务，让出CPU
                // 在单线程环境下，其他协程可能会添加任务
                sched.yield();
                continue;
            }
            
            // 获取任务
            std::function<void()> task = std::move(task_queue.front());
            task_queue.pop();
            
            // 执行任务
            task();
        }
    }
};

#endif // COROUTINE_POOL_H
