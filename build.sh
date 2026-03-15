#!/bin/bash
# 单线程协程调度器构建脚本

set -e  # 遇到错误立即退出

CXX=g++
CXXFLAGS="-std=c++17 -Wall -Wextra -O2"
DEBUG_FLAGS="-g"
LDFLAGS="-lpthread"

echo "=== Building Coroutine Scheduler ==="

# 编译服务器
echo "[1/3] Building server..."
$CXX $CXXFLAGS $DEBUG_FLAGS -o server coroutine.cpp io_ops.cpp server.cpp $LDFLAGS
echo "      server: OK"

# 编译测试程序
echo "[2/3] Building test..."
$CXX $CXXFLAGS $DEBUG_FLAGS -o test test.cpp coroutine.cpp io_ops.cpp $LDFLAGS
echo "      test: OK"

# 编译压力测试
echo "[3/3] Building benchmark..."
$CXX $CXXFLAGS -o benchmark benchmark.cpp $LDFLAGS
echo "      benchmark: OK"

echo ""
echo "=== Build Complete ==="
echo "Run './server' to start the HTTP server"
echo "Run './test' to run unit tests"
echo "Run './benchmark -h' for benchmark options"
