#ifndef COROUTINE_H
#define COROUTINE_H

#include <ucontext.h>
#include <functional>
#include <vector>
#include <unordered_map>
#include <sys/epoll.h>
#include <fcntl.h>
#include <unistd.h>
#include <algorithm>
#include <queue>
#include <set>

// 配置常量
constexpr int STACK_SIZE = 1024 * 64;  // 64KB栈
constexpr int DEFAULT_SERVER_PORT = 3333;
constexpr int MAX_EVENTS = 64;
constexpr int EPOLL_TIMEOUT_MS = 1000;

struct Coroutine {
    ucontext_t ctx;
    char* stack;  // 动态分配的栈
    std::function<void()> func;
    enum State {
        INIT,
        HOLD,
        EXEC,
        READY,
        FINISH,
        EXCEPT
    };
    State state;
    int fd;  // 关联的文件描述符
    
    Coroutine() : stack(nullptr), state(INIT), fd(-1) {}
    ~Coroutine();
};

class Scheduler {
public:
    Scheduler();
    ~Scheduler();
    
    // fd上下文结构
    struct fdcontext {
        int fd;
        enum Event {
            NONE = 0x00,
            READ = 0x01,
            WRITE = 0x04
        };

        struct fdevent {
            Coroutine* coro;
            std::function<void()> cb;
        };

        Event event = NONE;
        fdevent read;
        fdevent write;
    };

    void spawn(std::function<void()> f);
    void yield();
    void resume(int fd);
    void event_loop();
    
    static Scheduler* current();

    // 公共成员以便IO操作访问
    int epoll_fd;
    std::vector<Coroutine*> coroutines;
    std::unordered_map<int, Coroutine*> fd_to_coro;
    std::unordered_map<int, fdcontext*> fd_to_ctx;
    std::queue<Coroutine*> not_start_coro;
    int current_coro = -1;
    
    // 定时器相关
    std::unordered_map<int, Coroutine*> timer_to_coro;  // timerfd -> coroutine
    std::unordered_map<int, std::function<void()>> timer_callbacks;  // timerfd -> callback
    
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
    std::set<int> active_timers_;  // 活跃的timerfd集合
};

#endif
