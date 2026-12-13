#pragma once

// [P13a] Константи сну / пробудження media-модуля (SRC,off поза входом Player й у standby; SRC,<останнє> при вході на Player).
// Лише числа; логіка — core/module_sleep_logic.*, виконання — core/module_sleep.*. Прапорець — FEATURE_MODULE_SLEEP (features.h).

#include <stdint.h>

namespace module_sleep_cfg {

// Затримка сну після виходу з Player на інший вхід (скасовується, якщо вхід повернувся на Player раніше).
constexpr uint32_t kSleepDelayMs = 5000;

// Затримка сну при standby (і при холодному старті S3 в standby) після того, як лінк модуля став Online.
constexpr uint32_t kSleepOnStandbyMs = 0;

// Повтор SRC,off, якщо дзеркало модуля не показало src = off за цей час.
constexpr uint32_t kOffRetryMs = 3000;

// Лише коли «автозапуск» на S3 вимкнено: вікно, у якому після пробудження S3 шле ОДИН PAUSE, щойно модуль перейшов у play
// (контракт: після SRC,sd|usb модуль сам відновлює трек і грає; скан великої флешки до ≈ 26 с, м'який ліміт ≥ 60 с).
constexpr uint32_t kWakePauseWindowMs = 60000;

// Ім'я ключа в NVS-просторі `mp` (простір і blob `cfg` не змінюються).
constexpr const char* kNvsKeyLastSrc = "lsrc";

static_assert(kOffRetryMs >= 1000, "retry too frequent");
static_assert(kWakePauseWindowMs >= 30000, "window shorter than USB scan");

}  // namespace module_sleep_cfg
