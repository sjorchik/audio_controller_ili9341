#pragma once
// ТІЛЬКИ ДЛЯ ПК-ТЕСТУ input_route_test: заглушка config/defaults.h (справжній файл у чат не прикріплено).
// Значення kInputCount = 4 виведено зі static_assert у config/inputs_config.h. Ставити в -I РАНІШЕ за src.
#include <stdint.h>
namespace defaults {
constexpr uint8_t kInputCount = 4;
}
