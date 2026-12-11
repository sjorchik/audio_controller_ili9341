#pragma once

// Єдина мапа пінів проекту.
// Джерело: MASTER_SPEC, розділ 4.
// Заборонені піни ESP32-S3: GPIO 26..37 (flash/PSRAM), 19/20 (USB).
// Не змінювати без прямої вказівки.

#include <stdint.h>

namespace pins {

// --- Дисплей ILI9341 320×240 (SPI2 / FSPI; без MISO і тачскріна) ---
// [D1] Назви kSt7789* збережено (історичні, на них посилається код); значення пінів не змінено.
constexpr int kSt7789Sclk = 12;
constexpr int kSt7789Mosi = 11;
constexpr int kSt7789Cs   = 10;
constexpr int kSt7789Dc   = 9;
constexpr int kSt7789Rst  = 13;
constexpr int kSt7789Blk  = 14;   // LEDC PWM підсвітки

// --- I2S (PCM5102) ---
constexpr int kI2sBclk = 15;      // спільний з PCM1808 (slave)
constexpr int kI2sWs   = 17;      // LRCLK; спільний з PCM1808 (slave)
constexpr int kI2sDout = 18;      // ESP32 -> DIN PCM5102
constexpr int kI2sMclk = 16;      // MCLK для PCM1808: виводить I2S0 (setPinout) при LINE_PATH_ENABLE; PCM5102 не використовує
constexpr int kI2sDin  = 8;       // DIN <- PCM1808: читає I2S1 RX slave (audio/line_path)

// --- Софт-мʼют PCM5102 ---
constexpr int kXsmt = 45;         // active-low, зовнішній pulldown 10 кОм

// --- Standby підсилювача (вихід) ---
constexpr int kAmpStby = 46;      // 1 = працює, 0 = standby; strapping-пін (pulldown 10 кОм до GND)

// --- [P12a] Апаратний MUTE підсилювача (вихід) ---
// Рівень «підсилювач грає» — amp_cfg::kMuteRunLevelHigh (за словами власника: 1 = грає, 0 = мют).
// GPIO21 — колишній пін кнопки UP (кнопки на платі фізично немає, з P12a її прибрано з input/buttons.cpp).
// Потрібен зовнішній резистор 10 кОм GPIO21 -> GND: мют до старту прошивки й під час скидання.
// Керує лише audio/amp_standby (послідовність — core/amp_sequence). Прапорець: FEATURE_AMP_MUTE.
constexpr int kAmpMute = 21;

// --- Реле-селектор зовнішніх входів (P48a) ---
// ОДНЕ DPDT-реле на одному GPIO: вимкнено (LOW) = логічний вхід 1 (Computer), увімкнено (HIGH) = вхід 2 (Aux);
// [D2a] полярність протилежна старому пристрою; активний рівень — input_selector_cfg::kRelayActiveHigh
// (HIGH = Aux). Колишній SDA I2C (аудіочіпи й I2C вирізано). GPIO1 підтверджено роботою.
// Рекомендація до плати: pulldown на затворі / базі драйвера реле (тоді до begin() реле = Computer).
constexpr int kInputRelay = 1;

// --- [P6] Друге реле: вхід Player (media-модуль) ---
// HIGH = Player (вихід модуля -> PCM1808), LOW = шлях Computer / Aux (через реле kInputRelay).
// Пін призначено ПРЯМОЮ вказівкою власника (2026-12-03). Активний рівень — input_selector_cfg::kPlayerRelayActiveHigh.
// Реле на платі ще НЕ змонтоване: код від цього не залежить (пін просто виставляється).
// Рекомендація до плати: pulldown на затворі / базі драйвера реле (до begin() і під час скидання = LOW = не Player).
constexpr int kPlayerRelay = 2;

// --- Енкодер ---
constexpr int kEncA   = 4;        // PCNT
constexpr int kEncB   = 5;        // PCNT
constexpr int kEncBtn = 6;

// --- Кнопки ---
constexpr int kBtnPower = 7;
// [P12a] kBtnUp (GPIO21) ПРИБРАНО: пін віддано під pins::kAmpMute; кнопки UP на платі немає.
constexpr int kBtnDown  = 38;
constexpr int kBtnLeft  = 39;
constexpr int kBtnRight = 40;
constexpr int kBtnOk    = 41;

// --- IR приймач ---
constexpr int kIrIn = 47;         // RMT RX, active-low

// --- UART1: лінк з media-модулем (WROOM RX=GPIO32, TX=GPIO33), core/media_link.* [P1] ---
// Імена kUart1Tx / kUart1Rx лишаються (на них спирається static_assert в amp_standby.cpp).
constexpr int kUart1Tx = 42;
constexpr int kUart1Rx = 48;

// --- Консоль UART0 ---
constexpr int kUart0Tx = 43;
constexpr int kUart0Rx = 44;

}  // namespace pins

