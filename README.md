# 单线程协程调度器

基于 ucontext 和 epoll 实现的高性能单线程协程调度库，用于构建异步网络服务器。

## 特性

- **轻量级协程**: 使用 ucontext 实现用户态上下文切换，64KB 栈空间
- **IO 驱动调度**: 基于 epoll 的事件驱动，支持边缘触发模式
- **定时器支持**: 通过 timerfd 实现协程睡眠和超时控制
- **同步编程风格**: 异步 IO 操作以同步方式调用，代码更易读
- **高性能**: 单线程可达 16,000+ QPS

## 项目结构

```
├── include/coroutine/   # 公共头文件
│   ├── coroutine.hpp    # 统一入口
│   ├── scheduler.hpp    # 调度器
│   ├── async_io.hpp     # 异步IO
│   ├── timer.hpp        # 定时器
│   └── pool.hpp         # 协程池
├── src/                 # 库源码
├── examples/            # 使用示例
├── tests/               # 单元测试
└── CMakeLists.txt       # CMake构建
```

## 快速开始

### 编译安装

```bash
mkdir build && cd build
cmake ..
make
sudo make install
```

### 使用示例

```cpp
#include <coroutine/coroutine.hpp>

int main() {
    coroutine::Scheduler sched;
    
    // 创建协程
    sched.spawn([&]() {
        std::cout << "Hello from coroutine!" << std::endl;
        coroutine::async_sleep(100);  // 睡眠100ms
    });
    
    // 运行事件循环
    sched.event_loop();
    return 0;
}
```

编译：
```bash
g++ -std=c++17 main.cpp -lcoroutine -lpthread
```

## API

### 调度器

```cpp
coroutine::Scheduler sched;

// 创建协程
sched.spawn([]() { /* 协程代码 */ });

// 运行事件循环
sched.event_loop();
```

### 异步 IO

```cpp
// 异步读取
ssize_t n = coroutine::async_read(fd, buf, sizeof(buf));

// 异步写入
coroutine::async_write(fd, data, len);

// 异步接受连接
int client_fd = coroutine::async_accept(server_fd, nullptr, nullptr);

// 带超时的读取 (5秒超时)
ssize_t n = coroutine::async_read_timeout(fd, buf, sizeof(buf), 5000);
```

### 定时器

```cpp
// 睡眠 100ms
coroutine::async_sleep(100);
```

## 性能

| 并发数 | 请求总数 | 成功率 | QPS | 平均延迟 |
|--------|----------|--------|-----|----------|
| 100 | 100 | 100% | 9,286 | 0.06ms |
| 200 | 5,000 | 99.98% | 944 | 0.21ms |
| 500 | 10,000 | 100% | 16,391 | 0.42ms |

## 示例程序

### HTTP服务器

```bash
cd build
./examples/http_server
# 访问 http://localhost:3333
```

### 简单示例

```bash
cd build
./examples/simple
```

## 依赖

- Linux (epoll, timerfd)
- C++17 或更高
- CMake 3.10+

## License

MIT
