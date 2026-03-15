#include "coroutine.h"
#include "io_ops.h"
#include "coroutinepool.h"
#include <iostream>
#include <cassert>
#include <cstring>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <atomic>
#include <chrono>
#include <sys/wait.h>
#include <signal.h>

// 测试计数器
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
#define ASSERT_GT(a, b) if (!((a) > (b))) throw std::runtime_error("Assertion failed: " #a " <= " #b)

// ============================================
// 测试1: 基本协程调度
// ============================================
TEST(basic_coroutine) {
    Scheduler sched;
    int counter = 0;
    
    sched.spawn([&]() {
        counter++;
    });
    
    sched.spawn([&]() {
        counter += 10;
    });
    
    sched.event_loop();
    
    ASSERT_EQ(counter, 11);
}

// ============================================
// 测试2: 多个协程顺序执行
// ============================================
TEST(multiple_coroutines) {
    Scheduler sched;
    std::string result;
    
    for (int i = 0; i < 5; i++) {
        sched.spawn([&result, i]() {
            result += std::to_string(i);
        });
    }
    
    sched.event_loop();
    
    ASSERT_EQ(result.length(), 5);
}

// ============================================
// 测试3: 协程嵌套创建
// ============================================
TEST(nested_coroutine) {
    Scheduler sched;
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

// ============================================
// 测试4: 定时器睡眠
// ============================================
TEST(async_sleep_test) {
    Scheduler sched;
    auto start = std::chrono::steady_clock::now();
    bool sleep_done = false;
    
    sched.spawn([&]() {
        async_sleep(100);  // 睡眠100ms
        sleep_done = true;
    });
    
    sched.event_loop();
    
    auto end = std::chrono::steady_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);
    
    ASSERT_TRUE(sleep_done);
    ASSERT_TRUE(duration.count() >= 90);  // 允许10ms误差
}

// ============================================
// 测试5: 定时器精度
// ============================================
TEST(timer_precision) {
    Scheduler sched;
    std::vector<int> order;
    
    sched.spawn([&]() {
        order.push_back(1);
        async_sleep(50);
        order.push_back(2);
    });
    
    sched.spawn([&]() {
        order.push_back(3);
        async_sleep(10);
        order.push_back(4);
    });
    
    sched.event_loop();
    
    // 3和4应该在2之前，因为sleep时间更短
    ASSERT_EQ(order.size(), 4);
    ASSERT_EQ(order[0], 1);
    ASSERT_EQ(order[1], 3);
    // 4应该在2之前
    auto pos4 = std::find(order.begin(), order.end(), 4);
    auto pos2 = std::find(order.begin(), order.end(), 2);
    ASSERT_TRUE(pos4 < pos2);
}

// ============================================
// 辅助函数: 创建测试用的socket连接
// ============================================
static std::pair<int, int> create_socket_pair() {
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == -1) {
        throw std::runtime_error("socketpair failed");
    }
    // 设置非阻塞
    fcntl(sv[0], F_SETFL, O_NONBLOCK);
    fcntl(sv[1], F_SETFL, O_NONBLOCK);
    return {sv[0], sv[1]};
}

// ============================================
// 测试6: 异步读取
// ============================================
TEST(async_read_test) {
    auto [fd1, fd2] = create_socket_pair();
    
    Scheduler sched;
    char buf[100] = {0};
    bool read_done = false;
    
    // 写入端
    sched.spawn([fd2]() {
        const char* msg = "Hello";
        if (write(fd2, msg, 5) < 0) {
            // 写入失败，忽略
        }
        close(fd2);
    });
    
    // 读取端
    sched.spawn([&, fd1]() {
        ssize_t n = async_read(fd1, buf, sizeof(buf));
        read_done = (n == 5);
        close(fd1);
    });
    
    sched.event_loop();
    
    ASSERT_TRUE(read_done);
    ASSERT_EQ(std::string(buf), "Hello");
}

// ============================================
// 测试7: 异步写入
// ============================================
TEST(async_write_test) {
    auto [fd1, fd2] = create_socket_pair();
    
    Scheduler sched;
    char buf[100] = {0};
    bool write_done = false;
    
    // 写入端
    sched.spawn([&, fd1]() {
        ssize_t n = async_write(fd1, "World", 5);
        write_done = (n == 5);
        close(fd1);
    });
    
    // 读取端（同步读取）
    sched.spawn([fd2, &buf]() {
        ssize_t n = read(fd2, buf, sizeof(buf) - 1);
        (void)n;
        close(fd2);
    });
    
    sched.event_loop();
    
    ASSERT_TRUE(write_done);
    ASSERT_EQ(std::string(buf), "World");
}

// ============================================
// 测试8: 大数据量写入（测试EPOLLOUT）
// ============================================
TEST(large_write_test) {
    auto [fd1, fd2] = create_socket_pair();
    
    // 减小接收缓冲区以触发EAGAIN
    int buf_size = 4096;
    setsockopt(fd2, SOL_SOCKET, SO_RCVBUF, &buf_size, sizeof(buf_size));
    
    Scheduler sched;
    std::string large_data(100000, 'X');  // 100KB数据
    ssize_t total_written = 0;
    
    // 写入协程
    sched.spawn([&, fd1]() {
        total_written = async_write(fd1, large_data.c_str(), large_data.size());
        close(fd1);
    });
    
    // 读取协程
    sched.spawn([fd2]() {
        char buf[4096];
        ssize_t n;
        while ((n = read(fd2, buf, sizeof(buf))) > 0) {
            // 持续读取
        }
        close(fd2);
    });
    
    sched.event_loop();
    
    ASSERT_EQ(total_written, 100000);
}

// ============================================
// 测试9: 读取超时
// ============================================
TEST(read_timeout_test) {
    auto [fd1, fd2] = create_socket_pair();
    
    Scheduler sched;
    bool timeout_occurred = false;
    
    sched.spawn([&, fd1, fd2]() {
        char buf[100];
        ssize_t n = async_read_timeout(fd1, buf, sizeof(buf), 100);  // 100ms超时
        timeout_occurred = (n == -1 && errno == ETIMEDOUT);
        close(fd1);
        close(fd2);
    });
    
    sched.event_loop();
    
    ASSERT_TRUE(timeout_occurred);
}

// ============================================
// 测试10: 简单任务执行器
// ============================================
TEST(simple_task_executor) {
    Scheduler sched;
    SimpleTaskExecutor executor(sched);
    std::atomic<int> counter{0};
    
    for (int i = 0; i < 5; i++) {
        executor.submit([&counter]() {
            counter++;
        });
    }
    
    // 运行事件循环
    sched.event_loop();
    
    ASSERT_EQ(counter.load(), 5);
}

// ============================================
// 测试11: 协程池添加任务
// ============================================
TEST(coroutine_pool_add_task) {
    Scheduler sched;
    CoroutinePool pool(sched, 3);
    
    // 验证协程池创建成功
    ASSERT_TRUE(!pool.is_stopped());
    
    pool.shutdown();
    ASSERT_TRUE(pool.is_stopped());
}

// ============================================
// 测试11: HTTP服务器功能
// ============================================
TEST(http_server_test) {
    // 启动服务器
    pid_t server_pid = fork();
    if (server_pid == 0) {
        // 子进程运行服务器
        execl("./server", "./server", nullptr);
        exit(1);
    }
    
    // 等待服务器启动
    usleep(500000);  // 500ms
    
    // 发送HTTP请求
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in addr;
    addr.sin_family = AF_INET;
    addr.sin_port = htons(3333);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
    
    bool success = false;
    if (connect(sock, (struct sockaddr*)&addr, sizeof(addr)) == 0) {
        const char* request = "GET / HTTP/1.1\r\nHost: localhost\r\n\r\n";
        send(sock, request, strlen(request), 0);
        
        char response[1024] = {0};
        recv(sock, response, sizeof(response) - 1, 0);
        
        // 验证响应包含"Hello World"
        success = (strstr(response, "Hello World") != nullptr);
    }
    
    close(sock);
    
    // 关闭服务器
    kill(server_pid, SIGTERM);
    waitpid(server_pid, nullptr, 0);
    
    ASSERT_TRUE(success);
}

// ============================================
// 测试12: 多连接并发
// ============================================
TEST(concurrent_connections) {
    // 启动服务器
    pid_t server_pid = fork();
    if (server_pid == 0) {
        execl("./server", "./server", nullptr);
        exit(1);
    }
    
    usleep(500000);
    
    const int NUM_CLIENTS = 5;
    int success_count = 0;
    
    for (int i = 0; i < NUM_CLIENTS; i++) {
        int sock = socket(AF_INET, SOCK_STREAM, 0);
        struct sockaddr_in addr;
        addr.sin_family = AF_INET;
        addr.sin_port = htons(3333);
        inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
        
        if (connect(sock, (struct sockaddr*)&addr, sizeof(addr)) == 0) {
            const char* request = "GET / HTTP/1.1\r\nHost: localhost\r\n\r\n";
            send(sock, request, strlen(request), 0);
            
            char response[1024] = {0};
            recv(sock, response, sizeof(response) - 1, 0);
            
            if (strstr(response, "Hello World") != nullptr) {
                success_count++;
            }
        }
        close(sock);
    }
    
    kill(server_pid, SIGTERM);
    waitpid(server_pid, nullptr, 0);
    
    ASSERT_EQ(success_count, NUM_CLIENTS);
}

// ============================================
// 测试13: 协程异常处理
// ============================================
TEST(coroutine_exception) {
    Scheduler sched;
    
    sched.spawn([&]() {
        throw std::runtime_error("test exception");
    });
    
    sched.spawn([&]() {
        // 正常协程
    });
    
    // 应该能正常结束
    sched.event_loop();
    
    ASSERT_TRUE(sched.coroutines.empty());
}

// ============================================
// 测试14: 定时器清理
// ============================================
TEST(timer_cleanup) {
    Scheduler sched;
    int counter = 0;
    
    sched.spawn([&]() {
        // 创建定时器但不等待，直接退出
        int timer_fd = sched.create_timer(1000);
        sched.remove_timer(timer_fd);
        counter = 1;
    });
    
    sched.event_loop();
    
    ASSERT_EQ(counter, 1);
}

// ============================================
// 主函数
// ============================================
int main() {
    std::cout << "======================================" << std::endl;
    std::cout << "  Coroutine Scheduler Test Suite" << std::endl;
    std::cout << "======================================" << std::endl << std::endl;
    
    // 基础测试
    std::cout << "--- Basic Tests ---" << std::endl;
    RUN_TEST(basic_coroutine);
    RUN_TEST(multiple_coroutines);
    RUN_TEST(nested_coroutine);
    
    // 定时器测试
    std::cout << std::endl << "--- Timer Tests ---" << std::endl;
    RUN_TEST(async_sleep_test);
    RUN_TEST(timer_precision);
    RUN_TEST(timer_cleanup);
    
    // IO测试
    std::cout << std::endl << "--- IO Tests ---" << std::endl;
    RUN_TEST(async_read_test);
    RUN_TEST(async_write_test);
    RUN_TEST(large_write_test);
    RUN_TEST(read_timeout_test);
    
    // 协程池测试
    std::cout << std::endl << "--- Pool Tests ---" << std::endl;
    RUN_TEST(simple_task_executor);
    RUN_TEST(coroutine_pool_add_task);
    
    // 集成测试
    std::cout << std::endl << "--- Integration Tests ---" << std::endl;
    RUN_TEST(http_server_test);
    RUN_TEST(concurrent_connections);
    
    // 异常测试
    std::cout << std::endl << "--- Exception Tests ---" << std::endl;
    RUN_TEST(coroutine_exception);
    
    // 总结
    std::cout << std::endl << "======================================" << std::endl;
    std::cout << "  Results: " << tests_passed << " passed, " 
              << tests_failed << " failed" << std::endl;
    std::cout << "======================================" << std::endl;
    
    return tests_failed > 0 ? 1 : 0;
}
