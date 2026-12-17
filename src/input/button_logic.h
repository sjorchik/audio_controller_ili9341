#pragma once

// [P17a] Чисті рішення драйвера кнопок для режиму «повтор + довге» (зараз лише DOWN).
// Без Arduino / FreeRTOS — тестується на ПК (test/button_logic_test.cpp).

#include <stdint.h>

namespace button_logic {

enum class Release : uint8_t {
    None,       // відпускання без події
    Short,      // звичайне коротке (не було ні довгого, ні повторів)
    LateShort,  // повтори вже пішли, але поріг довгого ще не досягнуто
};

// Чи слати довге під час повторів: один раз за натискання.
constexpr bool longDuringRepeat(bool longWithRepeat, bool longSent, uint32_t heldMs, uint32_t longMs) {
    return longWithRepeat && !longSent && heldMs >= longMs;
}

constexpr Release onRelease(bool longWithRepeat, bool longSent, bool repeating) {
    return longSent      ? Release::None
           : !repeating  ? Release::Short
           : longWithRepeat ? Release::LateShort
                            : Release::None;
}

}  // namespace button_logic
