#include "coroutine.h"
#include "io_ops.h"
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <string.h>
#include <unistd.h>
#include <iostream>

void handle_client(int client_fd) {
    char buf[1024];
    ssize_t n = async_read(client_fd, buf, sizeof(buf));
    if (n > 0) {
        const char* resp = "HTTP/1.1 200 OK\r\nContent-Length: 12\r\n\r\nHello World!";
        async_write(client_fd, resp, strlen(resp));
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
        perror("setsockopt");
        close(server_fd);
        return 1;
    }
    
    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEPORT, &opt, sizeof(opt)) == -1) {
	perror("setsockopt");
	close(server_fd);
	return 1;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(3333);
    
    
    if (bind(server_fd, (struct sockaddr*)&addr, sizeof(addr)) == -1) {
        perror("bind");
        return 1;
    }
    
    if (listen(server_fd, SOMAXCONN) == -1) {
        perror("listen");
        return 1;
    }
    
    fcntl(server_fd, F_SETFL, O_NONBLOCK);
    
    Scheduler sched;
    
    sched.spawn([&]() {
        while (true) {
            int client_fd = async_accept(server_fd, nullptr, nullptr);
            if (client_fd == -1) continue;
            // create a coroutine for each conn
            sched.spawn([client_fd]() {
                handle_client(client_fd);
            });
        }
    });
    
    sched.event_loop();
    
    close(server_fd);
    return 0;
}
