# 测试目录CMakeLists.txt
add_executable(coroutine_test test_main.cpp)
target_link_libraries(coroutine_test PRIVATE coroutine_static)

add_test(NAME CoroutineTest COMMAND coroutine_test)
