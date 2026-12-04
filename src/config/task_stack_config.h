#pragma once

// [P7] Розміри стеків системних задач, що не належать жодному модулю.
// Лише loopTask (Arduino): задається в main.cpp через SET_LOOP_TASK_STACK_SIZE.

#include <stddef.h>

namespace mem_cfg {

// Стек loopTask (ядро 1), байт. Було 8192 (дефолт Arduino). Виміряно (радіо, після повного setup()):
// мінімум вільного 5196 Б, тобто використано ≈ 3 КБ. 6144 лишає ≥ 3 КБ запасу на піку setup().
// Якщо `[TASK] loopTask stackFreeMin` < 2000 Б — повернути 8192.
constexpr size_t kLoopTaskStackBytes = 6144;

}  // namespace mem_cfg
