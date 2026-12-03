#pragma once

// [P6] Чиста логіка «логічний вхід -> стан двох реле» (без Arduino / FreeRTOS; тестується на ПК).
// Реле 1 (pins::kInputRelay): aux = true -> Aux, false -> Computer. Реле 2 (pins::kPlayerRelay): player = true -> Player,
// false -> шлях Computer / Aux. Реле 1 стоїть ПЕРЕД реле 2, тож коли player = true, стан реле 1 нечутний.
// Правила:
//   1 (Computer): aux = false, player = false
//   2 (Aux):      aux = true,  player = false
//   3 (Player):   player = true, aux НЕ змінюється (GPIO реле 1 не чіпаємо)
//   0 (радіо) і будь-яке інше значення: реле НЕ чіпаємо (routeFor повертає false, out = prev).
// Полярність (HIGH / LOW) тут не розглядається: її застосовує audio/input_selector (input_selector_cfg).

#include <stdint.h>

namespace input_route {

struct RelayState {
    bool aux;     // реле 1 увімкнено (Aux)
    bool player;  // реле 2 увімкнено (Player)
};

// Стан після input_selector::begin(): обидва реле вимкнені = Computer.
constexpr RelayState kStartState = {false, false};

inline bool sameState(const RelayState& a, const RelayState& b) {
    return a.aux == b.aux && a.player == b.player;
}

// Обчислює бажаний стан реле для логічного входу. true — вхід комутується реле, out = новий стан.
// false — вхід реле не чіпає (0 або недійсний), out = prev. Не має побічних ефектів і не залежить від UB.
bool routeFor(uint8_t logicalInput, const RelayState& prev, RelayState& out);

}  // namespace input_route
