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

const int STACK_SIZE = 1024 * 64;  // 64KB栈

struct Coroutine {
    ucontext_t ctx;
    char stack[STACK_SIZE];
    std::function<void()> func;
    bool is_finished;
    int fd;  // 关联的文件描述符
};

class Scheduler {
public:
    Scheduler();
    ~Scheduler();
    
    void spawn(std::function<void()> f);
    void yield();
    void resume(int fd);
    void event_loop();
    
    static Scheduler* current();

    // 将私有成员改为public以便IO操作访问
    int epoll_fd;
    std::vector<Coroutine*> coroutines;
    std::unordered_map<int, Coroutine*> fd_to_coro;
    int current_coro = -1;

private:
    ucontext_t main_ctx;
    static thread_local Scheduler* instance;
};

#endif
