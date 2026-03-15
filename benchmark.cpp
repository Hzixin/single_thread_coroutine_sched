#include <iostream>
#include <vector>
#include <string>
#include <chrono>
#include <thread>
#include <atomic>
#include <cstring>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <netdb.h>
#include <algorithm>
#include <iomanip>
#include <csignal>
#include <climits>

// 压力测试配置
struct BenchmarkConfig {
    std::string host = "127.0.0.1";
    int port = 3333;
    int total_requests = 10000;
    int concurrent_connections = 100;
    int threads = 4;
    int timeout_ms = 5000;
    bool keep_alive = false;
    std::string request = "GET / HTTP/1.1\r\nHost: localhost\r\n\r\n";
};

// 统计数据
struct BenchmarkStats {
    std::atomic<int> total_requests{0};
    std::atomic<int> successful_requests{0};
    std::atomic<int> failed_requests{0};
    std::atomic<long long> total_bytes{0};
    std::atomic<long long> total_latency_us{0};
    std::atomic<int> min_latency_us{INT_MAX};
    std::atomic<int> max_latency_us{0};
    
    std::vector<int> latencies;  // 用于计算百分位
    
    void add_result(bool success, int bytes, int latency_us) {
        total_requests++;
        if (success) {
            successful_requests++;
            total_bytes += bytes;
            total_latency_us += latency_us;
            
            int old_min = min_latency_us.load();
            while (latency_us < old_min && !min_latency_us.compare_exchange_weak(old_min, latency_us));
            
            int old_max = max_latency_us.load();
            while (latency_us > old_max && !max_latency_us.compare_exchange_weak(old_max, latency_us));
        } else {
            failed_requests++;
        }
    }
};

// 全局变量用于信号处理
std::atomic<bool> g_running{true};

void signal_handler(int) {
    g_running = false;
    std::cout << "\n\nReceived interrupt signal, stopping..." << std::endl;
}

// 创建非阻塞socket连接
int create_connection(const std::string& host, int port, int timeout_ms) {
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) return -1;
    
    // 设置非阻塞
    int flags = fcntl(sock, F_GETFL, 0);
    fcntl(sock, F_SETFL, flags | O_NONBLOCK);
    
    struct sockaddr_in addr;
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    inet_pton(AF_INET, host.c_str(), &addr.sin_addr);
    
    // 非阻塞连接
    int ret = connect(sock, (struct sockaddr*)&addr, sizeof(addr));
    if (ret < 0 && errno != EINPROGRESS) {
        close(sock);
        return -1;
    }
    
    // 使用select等待连接完成
    if (ret < 0) {
        fd_set write_fds;
        FD_ZERO(&write_fds);
        FD_SET(sock, &write_fds);
        
        struct timeval tv;
        tv.tv_sec = timeout_ms / 1000;
        tv.tv_usec = (timeout_ms % 1000) * 1000;
        
        ret = select(sock + 1, nullptr, &write_fds, nullptr, &tv);
        if (ret <= 0) {
            close(sock);
            return -1;
        }
        
        // 检查连接是否成功
        int error = 0;
        socklen_t len = sizeof(error);
        if (getsockopt(sock, SOL_SOCKET, SO_ERROR, &error, &len) < 0 || error != 0) {
            close(sock);
            return -1;
        }
    }
    
    // 恢复阻塞模式
    fcntl(sock, F_SETFL, flags);
    
    return sock;
}

// 发送请求并接收响应
bool send_request(int sock, const std::string& request, std::string& response, int timeout_ms) {
    // 发送请求
    size_t sent = 0;
    while (sent < request.size()) {
        ssize_t n = send(sock, request.c_str() + sent, request.size() - sent, 0);
        if (n <= 0) return false;
        sent += n;
    }
    
    // 接收响应
    char buf[4096];
    response.clear();
    
    fd_set read_fds;
    struct timeval tv;
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    
    while (true) {
        FD_ZERO(&read_fds);
        FD_SET(sock, &read_fds);
        
        int ret = select(sock + 1, &read_fds, nullptr, nullptr, &tv);
        if (ret <= 0) return false;
        
        ssize_t n = recv(sock, buf, sizeof(buf) - 1, 0);
        if (n <= 0) break;
        
        buf[n] = '\0';
        response += buf;
        
        // 检查是否收到完整响应（简单检查Content-Length或连接关闭）
        if (response.find("\r\n\r\n") != std::string::npos) {
            // 检查Content-Length
            size_t pos = response.find("Content-Length: ");
            if (pos != std::string::npos) {
                int content_length = std::stoi(response.substr(pos + 16));
                size_t header_end = response.find("\r\n\r\n");
                if (response.size() >= header_end + 4 + content_length) {
                    break;
                }
            } else {
                break;  // 没有Content-Length，假设响应完整
            }
        }
    }
    
    return true;
}

// 工作线程函数
void worker_thread(const BenchmarkConfig& config, BenchmarkStats& stats, int /* thread_id */) {
    int requests_per_thread = config.total_requests / config.threads;
    int requests_made = 0;
    
    while (requests_made < requests_per_thread && g_running) {
        // 每次请求创建新连接（因为服务器是短连接模式）
        int sock = create_connection(config.host, config.port, config.timeout_ms);
        if (sock < 0) {
            stats.add_result(false, 0, 0);
            requests_made++;
            continue;
        }
        
        auto start = std::chrono::high_resolution_clock::now();
        
        std::string response;
        bool success = send_request(sock, config.request, response, config.timeout_ms);
        
        auto end = std::chrono::high_resolution_clock::now();
        auto latency_us = std::chrono::duration_cast<std::chrono::microseconds>(end - start).count();
        
        stats.add_result(success, response.size(), latency_us);
        requests_made++;
        
        // 关闭连接（服务器是短连接模式）
        close(sock);
    }
}

// 打印统计结果
void print_stats(const BenchmarkStats& stats, double duration_sec) {
    std::cout << "\n========================================" << std::endl;
    std::cout << "         Benchmark Results" << std::endl;
    std::cout << "========================================" << std::endl;
    
    std::cout << std::fixed << std::setprecision(2);
    
    std::cout << "\n[Request Statistics]" << std::endl;
    std::cout << "  Total Requests:      " << stats.total_requests.load() << std::endl;
    std::cout << "  Successful:          " << stats.successful_requests.load() << std::endl;
    std::cout << "  Failed:              " << stats.failed_requests.load() << std::endl;
    std::cout << "  Success Rate:        " 
              << (100.0 * stats.successful_requests.load() / std::max(1, stats.total_requests.load()))
              << "%" << std::endl;
    
    std::cout << "\n[Throughput]" << std::endl;
    std::cout << "  Requests/sec:        " 
              << (stats.total_requests.load() / duration_sec) << std::endl;
    std::cout << "  Transfer Rate:       " 
              << (stats.total_bytes.load() / duration_sec / 1024.0) << " KB/s" << std::endl;
    std::cout << "  Total Transfer:      " 
              << (stats.total_bytes.load() / 1024.0) << " KB" << std::endl;
    
    std::cout << "\n[Latency]" << std::endl;
    int min_lat = stats.min_latency_us.load();
    int max_lat = stats.max_latency_us.load();
    double avg_lat = (double)stats.total_latency_us.load() / std::max(1, stats.successful_requests.load());
    
    std::cout << "  Min:                 " << min_lat / 1000.0 << " ms" << std::endl;
    std::cout << "  Max:                 " << max_lat / 1000.0 << " ms" << std::endl;
    std::cout << "  Avg:                 " << avg_lat / 1000.0 << " ms" << std::endl;
    
    std::cout << "\n[Duration]" << std::endl;
    std::cout << "  Total Time:          " << duration_sec << " seconds" << std::endl;
    
    std::cout << "========================================" << std::endl;
}

// 运行压力测试
void run_benchmark(const BenchmarkConfig& config) {
    std::cout << "Starting benchmark..." << std::endl;
    std::cout << "  Target: " << config.host << ":" << config.port << std::endl;
    std::cout << "  Total Requests: " << config.total_requests << std::endl;
    std::cout << "  Concurrent Connections: " << config.concurrent_connections << std::endl;
    std::cout << "  Threads: " << config.threads << std::endl;
    std::cout << std::endl;
    
    BenchmarkStats stats;
    std::vector<std::thread> threads;
    
    auto start_time = std::chrono::high_resolution_clock::now();
    
    // 启动工作线程
    for (int i = 0; i < config.threads; i++) {
        threads.emplace_back(worker_thread, std::ref(config), std::ref(stats), i);
    }
    
    // 等待所有线程完成
    for (auto& t : threads) {
        t.join();
    }
    
    auto end_time = std::chrono::high_resolution_clock::now();
    double duration = std::chrono::duration<double>(end_time - start_time).count();
    
    print_stats(stats, duration);
}

// 打印使用帮助
void print_usage(const char* program) {
    std::cout << "Usage: " << program << " [options]" << std::endl;
    std::cout << "\nOptions:" << std::endl;
    std::cout << "  -h <host>           Server host (default: 127.0.0.1)" << std::endl;
    std::cout << "  -p <port>           Server port (default: 3333)" << std::endl;
    std::cout << "  -n <requests>       Total number of requests (default: 10000)" << std::endl;
    std::cout << "  -c <connections>    Concurrent connections (default: 100)" << std::endl;
    std::cout << "  -t <threads>        Number of threads (default: 4)" << std::endl;
    std::cout << "  -k                  Enable keep-alive connections" << std::endl;
    std::cout << "  --help              Show this help message" << std::endl;
}

int main(int argc, char* argv[]) {
    signal(SIGINT, signal_handler);
    
    BenchmarkConfig config;
    
    // 解析命令行参数
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        if (arg == "-h" && i + 1 < argc) {
            config.host = argv[++i];
        } else if (arg == "-p" && i + 1 < argc) {
            config.port = std::stoi(argv[++i]);
        } else if (arg == "-n" && i + 1 < argc) {
            config.total_requests = std::stoi(argv[++i]);
        } else if (arg == "-c" && i + 1 < argc) {
            config.concurrent_connections = std::stoi(argv[++i]);
        } else if (arg == "-t" && i + 1 < argc) {
            config.threads = std::stoi(argv[++i]);
        } else if (arg == "-k") {
            config.keep_alive = true;
        } else if (arg == "--help") {
            print_usage(argv[0]);
            return 0;
        }
    }
    
    run_benchmark(config);
    
    return 0;
}
