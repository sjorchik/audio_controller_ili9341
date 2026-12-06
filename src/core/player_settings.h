#pragma once

// [P5a] Налаштування media-плеєра на S3: AUTOSTART і LVL по джерелах (sd / usb / bt). Зберігаються в ОКРЕМОМУ просторі
// NVS `mp` (один компактний blob з версією й CRC-8; Settings / blob NVS v11 не чіпаємо). Модуль не зберігає LVL і
// може перезапускатись, тому S3 шле значення після кожного HELLO -> READY через MediaLink::setInitialValuesProvider().
// «Невстановлено» (null) значення модулю НЕ шлеться: рівні лишаються за модулем (0 дБ), AUTOSTART — його NVS.
//
// Потоки: читання й apply() — безблокувальні (одне атомарне слово), безпечні з async_tcp, media_link і AppController.
// Запис у NVS — лише flushIfDue() / flush() із задачі AppController (внутрішній стек; нових задач немає).
// Провайдер викликається з задачі media_link ПІД м'ютексом лінка — він лише читає атомік (без блокувань).
// Логіка — core/player_settings_logic.* (тести на ПК).

#include <stdint.h>

#include "config/features.h"  // [P10a] PLAYER_DEBUG
#include "core/player_settings_logic.h"

class PlayerSettings {
public:
    // Читає NVS `mp` (відсутній / пошкоджений blob -> усе null, без аварій) і реєструє провайдер початкових значень.
    // Викликати ДО MediaLink::begin() (дозволено й після: тоді значення підуть при наступному HELLO). Повторний виклик безпечний.
    static bool begin();

    // Поточні значення (знімок).
    static player_settings::Values get();

    // Зливає часткове оновлення; ставить прапорець запису. true — значення змінились.
    static bool apply(const player_settings::Partial& p);

    // Лічильник входів лінку в Online (збільшується провайдером). Для рішення про паузу в AppController.
    static uint32_t onlineEpoch();

#if PLAYER_DEBUG
    // Діагностика: маска skip, яку провайдер віддав ядру при останньому Online (біти як MediaLinkCore::InitialValues::Skip);
    // 0xFF = провайдер відповів «нічого слати» (false).
    static uint8_t lastInitialSkip();
#endif

    // Запис у NVS, якщо є зміни й минув kSaveDebounceMs від останньої. Лише з задачі AppController.
    static void flushIfDue(uint32_t nowMs);

    // Негайний запис (перед standby / перезапуском). Лише з задачі AppController. true — немає змін або записано.
    static bool flush();
};
