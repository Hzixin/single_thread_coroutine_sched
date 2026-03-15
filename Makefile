# Makefile for Single-Thread Coroutine Scheduler

CXX = g++
CXXFLAGS = -std=c++17 -Wall -Wextra -O2
DEBUG_FLAGS = -g
LDFLAGS = -lpthread

# 源文件
SRCS = coroutine.cpp io_ops.cpp
HEADERS = coroutine.h io_ops.h coroutinepool.h

# 目标
TARGETS = server test benchmark

# 默认目标
all: $(TARGETS)

# 服务器
server: server.cpp $(SRCS) $(HEADERS)
	$(CXX) $(CXXFLAGS) $(DEBUG_FLAGS) -o $@ server.cpp $(SRCS) $(LDFLAGS)

# 测试程序
test: test.cpp $(SRCS) $(HEADERS)
	$(CXX) $(CXXFLAGS) $(DEBUG_FLAGS) -o $@ test.cpp $(SRCS) $(LDFLAGS)

# 压力测试
benchmark: benchmark.cpp
	$(CXX) $(CXXFLAGS) -o $@ benchmark.cpp $(LDFLAGS)

# 运行测试
run-test: test
	./test

# 运行服务器
run-server: server
	./server

# 清理
clean:
	rm -f $(TARGETS) *.o

# 重新构建
rebuild: clean all

.PHONY: all clean rebuild run-test run-server
