#include "coroutine.h"
#include "io_ops.h"
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <string.h>
#include <unistd.h>
#include <iostream>

// 简单的HTTP响应
const char* HTTP_RESPONSE = 
    "HTTP/1.1 200 OK\r\n"
    "Content-Type: text/html\r\n"
    "Content-Length: 13\r\n"
    "\r\n"
    "Hello World!\n";

void handle_client(int client_fd) {
    char buf[1024];
    
    // 使用带超时的读取，防止慢速攻击
    ssize_t n = async_read_timeout(client_fd, buf, sizeof(buf) - 1, 5000);
    
    if (n > 0) {
        buf[n] = '\0';
        // 打印请求（调试用）
        // std::cout << "Request: " << buf << std::endl;
        
        // 使用带超时的写入
        async_write_timeout(client_fd, HTTP_RESPONSE, strlen(HTTP_RESPONSE), 5000);
    } else if (n < 0) {
        // 读取错误或超时
        std::cerr << "Client read error or timeout" << std::endl;
    }
    
    close(client_fd);
}

int main() {
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd == -1) {
        perror("socket");
        return 1;
    }
    
    // 设置地址复用
    int opt = 1;
    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) == -1) {
        perror("setsockopt SO_REUSEADDR");
        close(server_fd);
        return 1;
    }
    
    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEPORT, &opt, sizeof(opt)) == -1) {
        perror("setsockopt SO_REUSEPORT");
        close(server_fd);
        return 1;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(DEFAULT_SERVER_PORT);
    
    if (bind(server_fd, (struct sockaddr*)&addr, sizeof(addr)) == -1) {
        perror("bind");
        close(server_fd);
        return 1;
    }
    
    if (listen(server_fd, SOMAXCONN) == -1) {
        perror("listen");
        close(server_fd);
        return 1;
    }
    
    // 设置非阻塞
    fcntl(server_fd, F_SETFL, O_NONBLOCK);
    
    std::cout << "Server listening on port " << DEFAULT_SERVER_PORT << std::endl;
    
    Scheduler sched;
    
    // 创建接受连接的协程
    sched.spawn([&]() {
        while (true) {
            int client_fd = async_accept(server_fd, nullptr, nullptr);
            if (client_fd == -1) {
                std::cerr << "accept error" << std::endl;
                continue;
            }
            
            // 为每个连接创建独立协程
            sched.spawn([client_fd]() {
                handle_client(client_fd);
            });
        }
    });
    
    // 运行事件循环
    sched.event_loop();
    
    close(server_fd);
    return 0;
}
