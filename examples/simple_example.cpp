/**
 * @file simple_example.cpp
 * @brief 简单的协程使用示例
 * 
 * 这个示例展示了如何使用协程库：
 * 1. 创建调度器
 * 2. 生成协程
 * 3. 使用定时器
 */

#include <coroutine/coroutine.hpp>
#include <iostream>

int main() {
    // 创建调度器
    coroutine::Scheduler sched;
    
    // 示例1: 简单的协程
    std::cout << "=== Example 1: Simple Coroutine ===" << std::endl;
    int counter = 0;
    
    sched.spawn([&]() {
        std::cout << "Coroutine 1: start" << std::endl;
        counter++;
        std::cout << "Coroutine 1: counter = " << counter << std::endl;
    });
    
    sched.spawn([&]() {
        std::cout << "Coroutine 2: start" << std::endl;
        counter += 10;
        std::cout << "Coroutine 2: counter = " << counter << std::endl;
    });
    
    // 运行事件循环
    sched.event_loop();
    
    std::cout << "Final counter: " << counter << std::endl;
    
    // 示例2: 使用定时器
    std::cout << "\n=== Example 2: Timer ===" << std::endl;
    
    coroutine::Scheduler sched2;
    int order = 0;
    
    sched2.spawn([&]() {
        std::cout << "Task A: waiting 100ms..." << std::endl;
        int my_order = ++order;
        coroutine::async_sleep(100);
        std::cout << "Task A: done (order " << my_order << ", now " << order << ")" << std::endl;
    });
    
    sched2.spawn([&]() {
        std::cout << "Task B: waiting 50ms..." << std::endl;
        int my_order = ++order;
        coroutine::async_sleep(50);
        std::cout << "Task B: done (order " << my_order << ", now " << order << ")" << std::endl;
    });
    
    sched2.spawn([&]() {
        std::cout << "Task C: waiting 20ms..." << std::endl;
        int my_order = ++order;
        coroutine::async_sleep(20);
        std::cout << "Task C: done (order " << my_order << ", now " << order << ")" << std::endl;
    });
    
    sched2.event_loop();
    
    std::cout << "\nAll examples completed!" << std::endl;
    return 0;
}
