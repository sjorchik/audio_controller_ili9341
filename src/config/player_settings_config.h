#pragma once

// [P5a] Константи налаштувань media-плеєра (AUTOSTART, LVL по джерелах), які S3 зберігає й шле модулю після HELLO.
// Лише числа й імена; логіка — core/player_settings_logic.*, сховище — core/player_settings.*.
// Діапазон LVL — за docs/UART_CONTRACT.md розд. 4 (ціле -40..0). Верхню межу рівня (kLvlMaxDb) можна знизити
// одним рядком, коли власник проведе ступінчастий тест рівня на вході PCM1808 (див. «Застереження про рівень»).

#include <stddef.h>
#include <stdint.h>

namespace player_settings_cfg {

// --- NVS ---
constexpr const char* kNvsNamespace = "mp";   // окремий простір (blob NVS v11 / Settings не чіпаємо)
constexpr const char* kNvsKey = "cfg";
constexpr uint8_t kBlobVersion = 1;
constexpr size_t kBlobBytes = 6;              // [ver][autostart][sd][usb][bt][crc8]

// --- Діапазон LVL (дБ) ---
constexpr int kLvlMinDb = -40;
constexpr int kLvlMaxDb = 0;
constexpr int8_t kUnsetLvl = 127;             // «невстановлено» (S3 не шле значення модулю)

// --- Запис у NVS ---
constexpr uint32_t kSaveDebounceMs = 1500;    // тиша після останньої зміни, потім запис (із задачі AppController)

// --- Пауза після холодного старту ---
// Скільки чекати на перший STATE модуля після Online, щоб вирішити про PAUSE.
constexpr uint32_t kPauseWaitMs = 3000;

// --- Кодування blob: autostart ---
constexpr uint8_t kBlobAutoUnset = 0;
constexpr uint8_t kBlobAutoFalse = 1;
constexpr uint8_t kBlobAutoTrue = 2;

static_assert(kLvlMinDb < kLvlMaxDb, "lvl range");
static_assert(kLvlMinDb >= -128 && kLvlMaxDb <= 0, "lvl fits int8 and contract (<= 0 dB)");
static_assert(kUnsetLvl > kLvlMaxDb, "sentinel outside range");
static_assert(kLvlMaxDb - kLvlMinDb + 2 <= 127, "packed lvl fits 7 bits");

}  // namespace player_settings_cfg
