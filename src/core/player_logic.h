#pragma once

// [P2] Чиста логіка керування входом Player. Без Arduino / FreeRTOS / MediaLink — тестується на ПК
// (test/player_logic_test.cpp). AppController мапить Action -> Key і SrcId <-> media_proto::Source.

#include <stddef.h>
#include <stdint.h>

namespace player_logic {

// Джерела за контрактом (SRC,<bt|sd|usb|off>).
enum class SrcId : uint8_t { Off, Sd, Usb, Bt };

// Цикл довгого OK: SD -> USB -> BT -> SD; з Off (none) — SD.
SrcId nextSource(SrcId cur);

// Кнопки / дії пульта, що керують Player.
enum class Key : uint8_t { Left, Right, Ok };
enum class Cmd : uint8_t { None, Prev, Next, TogglePlayPause };

// Відображення «дія -> команда модуля». Не на вході Player — завжди None.
Cmd mapKey(Key k, uint8_t input, uint8_t playerInput);

// Pause при виході з Player: toInput = kNoInput для standby. Лише з Player і лише при Online.
constexpr uint8_t kNoInput = 0xFF;
bool shouldPauseOnLeave(uint8_t fromInput, uint8_t toInput, bool online, uint8_t playerInput, bool enabled);

// Не частіше за periodMs: true, якщо рядок логу можна друкувати (оновлює lastMs). Перший виклик — true.
bool allowLog(uint32_t nowMs, uint32_t& lastMs, uint32_t periodMs, bool& everLogged);

// Копіює src у dst (cap байт із '\0'), обрізаючи по межі UTF-8-символу; хвіст dst обнулено.
// Некоректні / обірвані послідовності в кінці відкидаються. Повертає довжину без '\0'.
size_t copyUtf8(char* dst, size_t cap, const char* src);

// Імʼя BT-пристрою публікується лише при bt=connected (після `src off` дзеркало модуля його лишає).
const char* publishBtName(bool btConnected, const char* name);

}  // namespace player_logic
