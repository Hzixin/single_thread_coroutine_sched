#ifndef COROUTINEPOOL_H
#define COROUTINEPOOL_H

#include <queue>
#include <functional>
#include <atomic>
#include "coroutine.h"

// 协程池 - 适配单线程协程环境
// 设计说明：
// 1. 工作协程会在空闲时yield等待
// 2. 需要外部调用wake_workers()来唤醒等待的协程
// 3. 调用shutdown()可以让所有工作协程退出
class CoroutinePool {
private:
    std::queue<std::function<void()>> task_queue_;
    Scheduler& sched_;
    int pool_size_;
    std::atomic<bool> stop_{false};
    std::atomic<int> waiting_workers_{0};
    int idle_timeout_ms_;  // 空闲超时，0表示无限等待

public:
    CoroutinePool(Scheduler& scheduler, int size = 10, int idle_timeout_ms = 0) 
        : sched_(scheduler), pool_size_(size), idle_timeout_ms_(idle_timeout_ms) {
        // 初始化工作协程
        for (int i = 0; i < pool_size_; ++i) {
            sched_.spawn([this]() { worker_routine(); });
        }
    }

    ~CoroutinePool() {
        shutdown();
    }

    // 添加任务
    void add_task(std::function<void()> task) {
        task_queue_.push(std::move(task));
    }
    
    // 获取任务数量
    size_t task_count() const {
        return task_queue_.size();
    }
    
    // 是否有任务
    bool has_task() const {
        return !task_queue_.empty();
    }
    
    // 是否已停止
    bool is_stopped() const {
        return stop_.load();
    }
    
    // 关闭协程池
    void shutdown() {
        stop_.store(true);
    }

private:
    void worker_routine() {
        while (!stop_.load()) {
            if (task_queue_.empty()) {
                // 没有任务，让出CPU让其他协程有机会添加任务
                sched_.yield();
                continue;
            }
            
            // 获取任务
            std::function<void()> task = std::move(task_queue_.front());
            task_queue_.pop();
            
            // 执行任务
            if (task) {
                task();
            }
        }
    }
};

// 简单的任务执行器 - 不使用无限循环的工作协程
// 每个任务创建一个新协程执行
class SimpleTaskExecutor {
private:
    Scheduler& sched_;
    std::atomic<int> pending_tasks_{0};

public:
    SimpleTaskExecutor(Scheduler& scheduler) : sched_(scheduler) {}
    
    void submit(std::function<void()> task) {
        pending_tasks_++;
        sched_.spawn([this, task = std::move(task)]() {
            task();
            pending_tasks_--;
        });
    }
    
    int pending_count() const {
        return pending_tasks_.load();
    }
    
    bool is_idle() const {
        return pending_tasks_.load() == 0;
    }
};

#endif // COROUTINE_POOL_H
