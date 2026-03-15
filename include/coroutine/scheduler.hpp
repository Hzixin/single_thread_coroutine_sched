#ifndef COROUTINE_SCHEDULER_HPP
#define COROUTINE_SCHEDULER_HPP

#include <ucontext.h>
#include <functional>
#include <vector>
#include <unordered_map>
#include <sys/epoll.h>
#include <set>
#include <unistd.h>

namespace coroutine {

// 配置常量
struct Config {
    static constexpr int STACK_SIZE = 1024 * 64;      // 64KB栈
    static constexpr int MAX_EVENTS = 64;             // epoll最大事件数
    static constexpr int EPOLL_TIMEOUT_MS = 1000;     // epoll超时
};

// 协程状态
enum class CoroutineState {
    INIT,     // 初始状态
    HOLD,     // 等待中
    EXEC,     // 执行中
    READY,    // 就绪
    FINISH,   // 正常结束
    EXCEPT    // 异常结束
};

// 前向声明
struct fdcontext;

// 协程结构
struct Coroutine {
    ucontext_t ctx;
    char* stack;
    std::function<void()> func;
    CoroutineState state;
    int fd;  // 关联的文件描述符
    
    Coroutine();
    ~Coroutine();
};

// 调度器
class Scheduler {
public:
    Scheduler();
    ~Scheduler();
    
    // 创建协程
    void spawn(std::function<void()> f);
    
    // 让出CPU
    void yield();
    
    // 唤醒协程
    void resume(int fd);
    
    // 事件循环
    void event_loop();
    
    // 获取当前调度器实例
    static Scheduler* current();
    
    // 公共成员（供内部使用）
    int epoll_fd;
    std::vector<Coroutine*> coroutines;
    std::unordered_map<int, Coroutine*> fd_to_coro;
    std::unordered_map<int, Coroutine*> timer_to_coro;
    std::unordered_map<int, std::function<void()>> timer_callbacks;
    int current_coro = -1;
    
    // 定时器管理
    int create_timer(uint64_t ms, bool oneshot = true);
    void remove_timer(int timer_fd);
    void handle_timer_event(int timer_fd);
    
    // 资源清理
    void cleanup_fd(int fd);
    void cleanup_coroutine(Coroutine* coro);

private:
    ucontext_t main_ctx;
    static thread_local Scheduler* instance;
    std::set<int> active_timers_;
    std::unordered_map<int, fdcontext*> fd_to_ctx;
};

// fdcontext定义
struct fdcontext {
    int fd;
    struct fdevent {
        Coroutine* coro;
        std::function<void()> cb;
    };
    fdevent read;
    fdevent write;
};

} // namespace coroutine

#endif
