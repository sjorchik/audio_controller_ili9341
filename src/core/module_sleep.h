#pragma once

// [P13a] Сон і пробудження media-модуля: виконавець рішень core/module_sleep_logic.* (SRC,off / SRC,<останнє> / PAUSE через
// MediaLink) і сховище «останнього джерела» (NVS `mp`, ключ `lsrc`, 1 байт). Без нових задач: tick() викликається з
// AppController::syncPlayerState() (задача AppController, під s_lock — як PlayerSettings::flushIfDue).
// Прапорець FEATURE_MODULE_SLEEP = 0 — модуль не збирається в роботу (заглушки).

#include <stdint.h>

#include "config/features.h"
#include "core/media_state.h"

class ModuleSleep {
public:
    static void begin();   // читає NVS; безпечно викликати повторно
    // online — лінк Online; onPlayer — вхід Player І не standby; standby — логічний standby;
    // autostartOn — налаштування S3 «автозапуск» (не встановлено = true).
    static void tick(uint32_t nowMs, bool online, bool onPlayer, bool standby, bool autostartOn, const MediaState& ms);
    static uint8_t lastSourceCode();
};
