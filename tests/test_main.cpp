/**
 * @file test_main.cpp
 * @brief 协程库单元测试
 */

#include <coroutine/coroutine.hpp>
#include <iostream>
#include <cassert>
#include <cstring>
#include <sys/socket.h>
#include <unistd.h>
#include <fcntl.h>

static int tests_passed = 0;
static int tests_failed = 0;

#define TEST(name) void test_##name()
#define RUN_TEST(name) do { \
    std::cout << "Running " << #name << "... " << std::flush; \
    try { \
        test_##name(); \
        std::cout << "\033[32mPASSED\033[0m" << std::endl; \
        tests_passed++; \
    } catch (const std::exception& e) { \
        std::cout << "\033[31mFAILED: " << e.what() << "\033[0m" << std::endl; \
        tests_failed++; \
    } \
} while(0)

#define ASSERT_TRUE(cond) if (!(cond)) throw std::runtime_error("Assertion failed: " #cond)
#define ASSERT_EQ(a, b) if ((a) != (b)) throw std::runtime_error("Assertion failed: " #a " != " #b)

// 测试1: 基本协程调度
TEST(basic_coroutine) {
    coroutine::Scheduler sched;
    int counter = 0;
    
    sched.spawn([&]() { counter++; });
    sched.spawn([&]() { counter += 10; });
    
    sched.event_loop();
    ASSERT_EQ(counter, 11);
}

// 测试2: 定时器睡眠
TEST(async_sleep_test) {
    coroutine::Scheduler sched;
    bool done = false;
    
    sched.spawn([&]() {
        coroutine::async_sleep(10);
        done = true;
    });
    
    sched.event_loop();
    ASSERT_TRUE(done);
}

// 测试3: 嵌套协程
TEST(nested_coroutine) {
    coroutine::Scheduler sched;
    int counter = 0;
    
    sched.spawn([&]() {
        counter++;
        sched.spawn([&]() {
            counter += 10;
        });
    });
    
    sched.event_loop();
    ASSERT_EQ(counter, 11);
}

// 测试4: 协程池
TEST(task_executor) {
    coroutine::Scheduler sched;
    coroutine::SimpleTaskExecutor executor(sched);
    int counter = 0;
    
    for (int i = 0; i < 5; i++) {
        executor.submit([&counter]() {
            counter++;
        });
    }
    
    sched.event_loop();
    ASSERT_EQ(counter, 5);
}

int main() {
    std::cout << "======================================" << std::endl;
    std::cout << "  Coroutine Library Test Suite" << std::endl;
    std::cout << "======================================" << std::endl << std::endl;
    
    RUN_TEST(basic_coroutine);
    RUN_TEST(async_sleep_test);
    RUN_TEST(nested_coroutine);
    RUN_TEST(task_executor);
    
    std::cout << std::endl << "======================================" << std::endl;
    std::cout << "  Results: " << tests_passed << " passed, " 
              << tests_failed << " failed" << std::endl;
    std::cout << "======================================" << std::endl;
    
    return tests_failed > 0 ? 1 : 0;
}
