#pragma once

// [P5a] ЧИСТА логіка налаштувань плеєра (без Arduino / FreeRTOS / ArduinoJson) — тестується на ПК
// (test/player_settings_test.cpp):
//   1) модель налаштувань («невстановлено» = null) і часткове злиття;
//   2) blob NVS `mp` (версія + CRC-8) і пакування в одне слово для безблокувального знімка;
//   3) план «що слати модулю після HELLO» (null не шлемо);
//   4) СУВОРИЙ розбір тіла POST /api/player/settings і BT-дії; збірка JSON GET;
//   5) рішення про PAUSE після появи лінку (холодний старт S3 / перезапуск модуля).
// Контракт — docs/web_api.md §19, docs/UART_CONTRACT.md розд. 3–4.

#include <stddef.h>
#include <stdint.h>

#include "config/player_settings_config.h"
#include "core/media_protocol.h"

namespace player_settings {

// Слоти за порядком JSON ("sd", "usb", "bt"). Це НЕ порядок media_proto::LvlSlot (Bt, Sd, Usb) — мапінг у slotToProto().
enum Slot : uint8_t { kSd = 0, kUsb = 1, kBt = 2, kSlotCount = 3 };
const char* slotName(Slot s);                       // "sd" | "usb" | "bt"
media_proto::LvlSlot slotToProto(Slot s);

// ---------------------------------------------------------------------------------------------
// Модель
// ---------------------------------------------------------------------------------------------
constexpr int8_t kAutoUnset = -1;                   // autostart: -1 = null, 0 = false, 1 = true

struct Values {
    int8_t autostart;                               // kAutoUnset | 0 | 1
    int8_t lvl[kSlotCount];                         // player_settings_cfg::kUnsetLvl або -40..0
};

Values makeUnset();
bool isValidLvl(int v);                             // -40..0
bool isValid(const Values& v);

// Часткове оновлення (поле застосовується лише при has*; null = очистити значення).
struct Partial {
    bool hasAutostart;
    int8_t autostart;                               // kAutoUnset | 0 | 1
    bool hasLvl[kSlotCount];
    int8_t lvl[kSlotCount];                         // kUnsetLvl або -40..0
};

Partial makePartial();
bool partialIsEmpty(const Partial& p);
// Зливає p у v. Повертає true, якщо щось змінилось.
bool merge(Values& v, const Partial& p);
bool equal(const Values& a, const Values& b);

// ---------------------------------------------------------------------------------------------
// Blob NVS: [ver][autostart: 0 unset | 1 false | 2 true][sd][usb][bt][crc8]
// ---------------------------------------------------------------------------------------------
uint8_t crc8(const uint8_t* data, size_t len);
void encodeBlob(const Values& v, uint8_t out[player_settings_cfg::kBlobBytes]);
// false — довжина / версія / CRC / значення не за контрактом: out = усе «невстановлено».
bool decodeBlob(const uint8_t* data, size_t len, Values& out);

// Пакування в uint32 (autostart 2 біти, по 7 біт на LVL) для std::atomic.
uint32_t pack(const Values& v);
Values unpack(uint32_t w);

// ---------------------------------------------------------------------------------------------
// План відправки після HELLO (розд. 3 контракту: AUTOSTART, потім LVL; SHUF / REP / SCOPE S3 не зберігає — не шле)
// ---------------------------------------------------------------------------------------------
struct InitialPlan {
    bool sendAutostart;
    bool autostart;
    bool sendLvl[kSlotCount];
    int8_t lvl[kSlotCount];
    bool any;
};
InitialPlan planInitial(const Values& v);

// ---------------------------------------------------------------------------------------------
// Розбір тіла POST /api/player/settings
// ---------------------------------------------------------------------------------------------
enum class ParseErr : uint8_t { Ok, NoBody, InvalidJson, UnknownField, MissingField, InvalidValue, OutOfRange };
struct ParseResult {
    ParseErr err;
    const char* field;   // літерал або nullptr: UnknownField -> "unknown"; InvalidValue / OutOfRange -> "autostart" | "lvl" | "lvl.sd" ...
};
const char* errorCode(ParseErr e);                  // "no_body" | "invalid_json" | "unknown_field" | "missing_field" | "invalid_value" | "out_of_range"

// {"autostart":true|false|null, "lvl":{"sd":N|null,"usb":..,"bt":..}} — хоч одне поле; дублікат -> invalid_json.
ParseResult parseSettings(const char* body, size_t len, Partial& out);

// {"action":"pair"|"forget"}
enum class BtAction : uint8_t { Pair, Forget };
ParseResult parseBt(const char* body, size_t len, BtAction& out);

// ---------------------------------------------------------------------------------------------
// JSON відповіді GET /api/player/settings (числа й bool — екранування не потрібне)
// ---------------------------------------------------------------------------------------------
// {"autostart":true|false|null,"lvl":{"sd":..,"usb":..,"bt":..},"lvlMin":-40,"lvlMax":0}. Повертає довжину або 0.
size_t buildSettingsJson(char* out, size_t cap, const Values& v);

// ---------------------------------------------------------------------------------------------
// BT-дія: перевірка за дзеркалом модуля (модуль не підтверджує, ERR bad_state приходить асинхронно)
// ---------------------------------------------------------------------------------------------
enum class BtVerdict : uint8_t { Ok, LinkNotOnline, NotBtSource, BtBusy };
BtVerdict checkBtAction(BtAction a, bool linkOnline, media_proto::Source src, media_proto::BtStatus bt);
const char* btVerdictCode(BtVerdict v);             // nullptr для Ok

// ---------------------------------------------------------------------------------------------
// Пауза після появи лінку
// ---------------------------------------------------------------------------------------------
// Епоха = лічильник входів лінку в Online (збільшується провайдером початкових значень при кожному HELLO->READY).
// Нова епоха відкриває «вікно рішення» kPauseWaitMs; у ньому PAUSE шлеться ОДИН раз, якщо:
//   вхід НЕ Player або пристрій у standby, І модуль грає (play | scan). Idle / pause / stop — не шлемо (ERR bad_state);
//   pause / stop завершують рішення одразу, idle (стан ще не прийшов) чекає до кінця вікна.
struct PauseGate {
    uint32_t seenEpoch;
    bool pending;
    uint32_t startMs;
};
void gateInit(PauseGate& g, uint32_t currentEpoch);
// true, якщо для рішення потрібен стан модуля (дешевий фільтр перед MediaLink::getState()).
bool gateWantsState(const PauseGate& g, uint32_t epoch, bool online);
// true — послати PAUSE зараз (одноразово).
bool gateStep(PauseGate& g, uint32_t nowMs, uint32_t epoch, bool online, bool onPlayerActive,
              media_proto::PlayState play, uint32_t windowMs);

}  // namespace player_settings
