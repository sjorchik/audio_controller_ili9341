#pragma once

// Константи модуля audio/input_selector (реле-селектор зовнішніх входів).
// [Prompt 48a] Створено. Піни реле — лише в config/pins.h (pins::kInputRelay, pins::kPlayerRelay).
// [D2a] НОВИЙ ПРИСТРІЙ: полярність реле ПРОТИЛЕЖНА старому. Входи Computer (1) і Aux (2):
//   реле вимкнено (LOW)  = логічний вхід 1 (Computer),
//   реле увімкнено (HIGH) = логічний вхід 2 (Aux).
// [P6] ДРУГЕ реле (pins::kPlayerRelay): HIGH = вхід 3 (Player), LOW = шлях Computer / Aux (через перше реле).
// Радіо (0) реле НЕ чіпає. Рекомендація до плати (не код): pulldown на затворі / базі драйвера кожного реле, щоб до
// begin() і під час скидання обидва реле гарантовано були вимкнені (Computer).

#include <stdint.h>

#include "config/inputs_config.h"

namespace input_selector_cfg {

// true: рівень HIGH на піні = реле УВІМКНЕНО (Aux); false — інвертована схема (LOW = Aux).
// [D2a] Рішення власника: HIGH = Aux, LOW = Computer.
constexpr bool kRelayActiveHigh = true;

// [P6] true: рівень HIGH на pins::kPlayerRelay = реле Player УВІМКНЕНО (звук Player); false — інвертована схема.
// Рішення власника 2026-12-03: HIGH = Player.
constexpr bool kPlayerRelayActiveHigh = true;

// Пауза після перемикання реле (контакти й аналоговий сигнал на PCM1808 заспокоюються), перед розмʼютом.
// Саму паузу тримає ВИКЛИКАЧ (AppController): модуль неблокуючий. Значення НЕ виміряне.
// [P6] Та сама пауза після останнього запису ОБОХ реле (нового таймінгу немає).
constexpr uint32_t kRelaySettleMs = 30;

// Логічні входи, які комутує реле ([D2a] беруться з inputs_cfg).
constexpr uint8_t kInputComputer = inputs_cfg::kComputer;  // реле 1 вимкнено (LOW)
constexpr uint8_t kInputAux      = inputs_cfg::kAux;       // реле 1 увімкнено (HIGH)
constexpr uint8_t kInputPlayer   = inputs_cfg::kPlayer;    // [P6] реле 2 увімкнено (HIGH)

static_assert(kRelaySettleMs >= 1, "relay settle time must be >= 1 ms");
static_assert(kInputComputer != kInputAux && kInputComputer >= 1 && kInputAux >= 1,
              "relay inputs are external logical inputs (1..)");
static_assert(kInputPlayer != kInputComputer && kInputPlayer != kInputAux && kInputPlayer >= 1,
              "player input is a separate external logical input");

}  // namespace input_selector_cfg
