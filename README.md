# 单线程协程调度器

基于 ucontext 和 epoll 实现的高性能单线程协程调度器，用于构建异步网络服务器。

## 特性

- **轻量级协程**: 使用 ucontext 实现用户态上下文切换，64KB 栈空间
- **IO 驱动调度**: 基于 epoll 的事件驱动，支持边缘触发模式
- **定时器支持**: 通过 timerfd 实现协程睡眠和超时控制
- **同步编程风格**: 异步 IO 操作以同步方式调用，代码更易读
- **高性能**: 单线程可达 16,000+ QPS

## 项目结构

```
├── coroutine.h/cpp    # 协程核心实现
├── io_ops.h/cpp       # 异步 IO 操作
├── coroutinepool.h    # 协程池
├── server.cpp         # HTTP 服务器示例
├── test.cpp           # 单元测试
├── benchmark.cpp      # 压力测试工具
├── Makefile           # 构建配置
└── build.sh           # 构建脚本
```

## 快速开始

### 编译

```bash
make          # 编译所有目标
make server   # 只编译服务器
make test     # 只编译测试
```

或使用构建脚本：

```bash
./build.sh
```

### 运行 HTTP 服务器

```bash
./server
# Server listening on port 3333
```

测试：

```bash
curl http://localhost:3333/
# Hello World!
```

### 运行测试

```bash
make run-test
# 或
./test
```

### 压力测试

```bash
./benchmark -n 10000 -c 100 -t 4
```

参数说明：
- `-n <num>`: 总请求数
- `-c <num>`: 并发连接数
- `-t <num>`: 线程数

## API 使用

### 创建协程

```cpp
Scheduler sched;

sched.spawn([&]() {
    // 协程代码
    sched.yield();  // 让出 CPU
});

sched.event_loop();  // 运行事件循环
```

### 异步 IO

```cpp
// 异步读取
ssize_t n = async_read(fd, buf, sizeof(buf));

// 异步写入
async_write(fd, data, len);

// 异步接受连接
int client_fd = async_accept(server_fd, nullptr, nullptr);

// 带超时的读取 (5秒超时)
ssize_t n = async_read_timeout(fd, buf, sizeof(buf), 5000);
```

### 定时器

```cpp
// 睡眠 100ms
async_sleep(100);
```

## 性能测试结果

| 并发数 | 请求总数 | 成功率 | QPS | 平均延迟 |
|--------|----------|--------|-----|----------|
| 100 | 100 | 100% | 9,286 | 0.06ms |
| 200 | 5,000 | 99.98% | 944 | 0.21ms |
| 500 | 10,000 | 100% | 16,391 | 0.42ms |

## 设计原理

### 协程状态机

```
INIT → READY → EXEC → HOLD → FINISH
                   ↓
                 EXCEPT
```

- **INIT**: 初始状态，等待调度
- **EXEC**: 正在执行
- **HOLD**: 等待 IO 事件
- **FINISH**: 正常结束
- **EXCEPT**: 异常结束

### 事件循环

1. epoll_wait 等待 IO 事件
2. 根据事件类型唤醒对应协程
3. 协程执行直到 yield
4. 清理已完成的协程
5. 重复

## 注意事项

1. **单线程限制**: 所有协程在同一线程执行，CPU 密集型任务会阻塞其他协程
2. **栈大小**: 默认 64KB，可在 `coroutine.h` 中调整
3. **非阻塞 IO**: 所有 socket 必须设置为非阻塞模式

## 依赖

- Linux (epoll, timerfd)
- C++17 或更高
- g++ 或 clang++

## License

MIT
