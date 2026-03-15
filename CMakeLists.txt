cmake_minimum_required(VERSION 3.10)
project(coroutine VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall -Wextra -O2")

# 库源文件
set(LIB_SOURCES
    src/scheduler.cpp
    src/async_io.cpp
    src/timer.cpp
    src/pool.cpp
)

# 创建静态库
add_library(coroutine_static STATIC ${LIB_SOURCES})
target_include_directories(coroutine_static PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(coroutine_static PUBLIC pthread)

# 创建动态库
add_library(coroutine_shared SHARED ${LIB_SOURCES})
target_include_directories(coroutine_shared PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(coroutine_shared PUBLIC pthread)

# 设置输出名称
set_target_properties(coroutine_static PROPERTIES OUTPUT_NAME "coroutine")
set_target_properties(coroutine_shared PROPERTIES OUTPUT_NAME "coroutine")

# 编译示例
add_subdirectory(examples)

# 编译测试
enable_testing()
add_subdirectory(tests)

# 安装配置
include(GNUInstallDirs)

install(TARGETS coroutine_static coroutine_shared
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

install(DIRECTORY include/coroutine
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

# 生成pkg-config文件
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/coroutine.pc.in
    ${CMAKE_CURRENT_BINARY_DIR}/coroutine.pc @ONLY)

install(FILES ${CMAKE_CURRENT_BINARY_DIR}/coroutine.pc
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig
)
