#pragma once

// Прапорці можливостей.
// Використовуються для умовної компіляції та заглушок.

// Майбутній Bluetooth-модуль через UART1.
// У версії 1 не використовується.
#define ENABLE_BT_UART 0

// [P1] Лінк з media-модулем (ESP32-WROOM) по UART1: core/media_link.*, контракт docs/UART_CONTRACT.md.
// MEDIA_LINK = 0 — UART1 не чіпається, задача не створюється, MediaLink::* — заглушки.
#define MEDIA_LINK 1
// Серіал-лог [MEDIA]: зміни стану лінка, перші кадри, помилки модуля. У релізі 0.
#define MEDIA_LINK_DEBUG 0
// Консоль `media.*` у Serial (media.help). Читає Serial у задачі media_link — не вмикати разом з іншими
// Serial-тестами. У релізі 0.
#define MEDIA_LINK_TEST 0

// [P2] Серіал-лог [PLAYER]: команди керування входом Player, pause при виході. У релізі 0.
#define PLAYER_DEBUG 0

// VU-метр: загальний вимикач. 0 — VU немає ні на радіо, ні на зовнішніх входах
// (блок VU на екрані порожній, джерело VuSourceDecodedPcm вимкнено).
// Радіо: рівні з декодованих PCM-семплів (VuSourceDecodedPcm).
// Зовнішні входи: рівні з проходу line_path (PCM1808 -> DSP -> PCM5102, VuSourceLinePath);
// потребують LINE_PATH_ENABLE (config/line_path_config.h) і ENABLE_VU.
#define ENABLE_VU 1

// [Prompt 48a] Прапорців ENABLE_TDA7318 / ENABLE_PT2313L більше немає: аудіочіпи й I2C вирізано,
// входи 1 / 2 комутує реле (audio/input_selector, пін pins::kInputRelay).

// Веб-інтерфейс і mDNS.
#define ENABLE_WEB 1
#define ENABLE_MDNS 1

// Керування standby підсилювача виходом pins::kAmpStby (1 = працює, 0 = standby).
// 0 — пін не чіпається, логіка затримок в AppController вимкнена.
#define FEATURE_AMP_STANDBY 1

// [P12a] Апаратний MUTE підсилювача на pins::kAmpMute (GPIO21): мют ПЕРЕД падінням STBY і зняття ПІСЛЯ прогріву й
// розмюту ЦАП (проти хлопка при вимкненні / вмиканні). Потребує FEATURE_AMP_STANDBY.
// 0 — GPIO21 не чіпається, послідовність STBY ТОЧНО як до P12a.
#define FEATURE_AMP_MUTE 1

#if FEATURE_AMP_MUTE && !FEATURE_AMP_STANDBY
#error "FEATURE_AMP_MUTE requires FEATURE_AMP_STANDBY"
#endif


// [P13a] Сон / пробудження media-модуля: SRC,off поза входом Player і в standby, SRC,<останнє> при вході на Player,
// AUTOSTART модуля завжди 0 (автозапуск керує S3). 0 — поведінка точно як до P13a (включно з користувацьким AUTOSTART).
#define FEATURE_MODULE_SLEEP 1
