# HTTP服务器示例
add_executable(http_server http_server.cpp)
target_link_libraries(http_server PRIVATE coroutine_static)

# 简单示例
add_executable(simple simple_example.cpp)
target_link_libraries(simple PRIVATE coroutine_static)
