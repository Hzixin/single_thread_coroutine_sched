#ifndef COROUTINE_POOL_HPP
#define COROUTINE_POOL_HPP

#include <queue>
#include <functional>
#include <atomic>

namespace coroutine {

class Scheduler;

// 协程池 - 适配单线程协程环境
class CoroutinePool {
public:
    CoroutinePool(Scheduler& scheduler, int size = 10);
    ~CoroutinePool();
    
    void add_task(std::function<void()> task);
    size_t task_count() const;
    bool has_task() const;
    bool is_stopped() const;
    void shutdown();
    
    // 等待所有任务完成
    void wait_all();
    
    // 取消所有待处理任务
    void cancel_all();

private:
    void worker_routine();
    
    std::queue<std::function<void()>> task_queue_;
    Scheduler& sched_;
    int pool_size_;
    std::atomic<bool> stop_{false};
    std::atomic<int> active_workers_{0};
};

// 简单任务执行器 - 每个任务创建一个新协程
class SimpleTaskExecutor {
public:
    explicit SimpleTaskExecutor(Scheduler& scheduler);
    
    void submit(std::function<void()> task);
    int pending_count() const;
    bool is_idle() const;

private:
    Scheduler& sched_;
    std::atomic<int> pending_tasks_{0};
};

} // namespace coroutine

#endif
