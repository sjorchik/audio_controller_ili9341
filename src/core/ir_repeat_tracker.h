#pragma once

// [P16b] Чистий трекер натискання / утримання для протоколів без toggle-біта й repeat-кадру.
// Без Arduino / FreeRTOS. Не потокобезпечний: один власник (задача приймання IR).

#include <stdint.h>

namespace ir_repeat {

enum class Event : uint8_t {
    Press,   // новий код або пауза > kRepeatMaxGapMs
    Ignore,  // той самий код, з першого кадру минуло < kHoldStartMs
    Repeat,  // той самий код, з першого кадру минуло >= kHoldStartMs
};

class Tracker {
public:
    // nowMs — millis(); переповнення uint32_t обробляється коректно.
    Event feed(uint64_t code, uint32_t nowMs);

private:
    bool have_ = false;
    uint64_t code_ = 0;
    uint32_t lastMs_ = 0;
    uint32_t pressStartMs_ = 0;
};

}  // namespace ir_repeat
