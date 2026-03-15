#ifndef COROUTINE_TIMER_HPP
#define COROUTINE_TIMER_HPP

#include <cstdint>

namespace coroutine {

// 异步睡眠 - 挂起当前协程指定毫秒
void async_sleep(uint64_t ms);

} // namespace coroutine

#endif
