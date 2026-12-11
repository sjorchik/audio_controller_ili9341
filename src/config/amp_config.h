#pragma once

// Константи модуля audio/amp_standby та логіки standby підсилювача в AppController.
// Сам пін — pins::kAmpStby (GPIO46). Усі часові значення — у мілісекундах.
// Прапорець вимкнення всієї можливості — FEATURE_AMP_STANDBY у config/features.h.

#include <stdint.h>

// Serial-лог переходів пінів з міткою часу: "[AMP] t=<мс> stby on|off", "mute on", "unmute" (P12a).
// У релізі 0 (на час перевірки hwcheck_p12a.md власник ставить 1).
#define AMP_DEBUG 0

namespace amp_cfg {

// Рівень на піні, що означає «підсилювач працює». true: HIGH = працює, LOW = standby.
constexpr bool kRunLevelHigh = true;

// Прогрів після підняття піна: скільки Settle (під мʼютом) чекає, перш ніж AppController
// розмʼютить атенюатори. Типова вихідна ступінь виходить зі standby за 100..500 мс
// (залежить від конденсатора на виводі STBY/MUTE підсилювача). 400 мс — запас із середини
// діапазону; точне значення підібрати на слух (клацання при вмиканні -> збільшити).
// Прогрів рахується від моменту підняття піна, паралельно з kUnmuteDelayMs (250 мс):
// розмʼют настане через max(kUnmuteDelayMs, kAmpWakeMs).
constexpr uint32_t kAmpWakeMs = 400;

// Пауза між мʼютом атенюаторів і пониженням піна при вході в standby: щоб сигнал на вході
// підсилювача вже стих (I2C-запис мʼюту + розряд розділових конденсаторів + XSMT ЦАП
// при зупинці потоку). Задача не блокується: це таймер у tick().
constexpr uint32_t kAmpOffDelayMs = 200;

// Якщо мʼют атенюаторів так і не підтверджено (I2C не відповідає), пін усе одно
// опускається не пізніше цього часу від входу в standby (пристрій має вимкнутись).
// Більше за kMuteRetryMs (500), щоб встигли хоча б дві повторні спроби мʼюту.
constexpr uint32_t kAmpOffMuteWaitMs = 1500;

// --- [P12a] Апаратний MUTE підсилювача (pins::kAmpMute; прапорець FEATURE_AMP_MUTE) ---
// Рівень на піні MUTE, що означає «підсилювач грає». true: HIGH = грає, LOW = мют (за словами власника).
constexpr bool kMuteRunLevelHigh = true;

// Пауза після MUTE = 0 (вхід у standby / перезапуск): мют підсилювача має встигнути спрацювати, перш ніж
// виконуються решта кроків зупинки. Стартове припущення (підсилювач власника не названий) — підібрати на слух.
constexpr uint32_t kMuteSettleMs = 60;

// Пауза від моменту, коли тракт готовий (ЦАП розмючений XSMT / прохід Active), до MUTE = 1: перехідний процес
// самого ЦАПа (розмют XSMT) має пройти при ще замкненому мюті підсилювача. Стартове припущення — підібрати на слух.
constexpr uint32_t kAmpUnmuteDelayMs = 150;

static_assert(kMuteSettleMs + kAmpOffDelayMs <= kAmpOffMuteWaitMs,
              "kMuteSettleMs + kAmpOffDelayMs must fit into kAmpOffMuteWaitMs");
static_assert(kMuteSettleMs <= 2000 && kAmpUnmuteDelayMs <= 2000, "mute delays too long");

static_assert(kAmpWakeMs <= 5000, "kAmpWakeMs too long: device would feel unresponsive");
static_assert(kAmpOffDelayMs <= kAmpOffMuteWaitMs,
              "kAmpOffDelayMs must not exceed kAmpOffMuteWaitMs");

}  // namespace amp_cfg

