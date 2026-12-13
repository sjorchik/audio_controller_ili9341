#pragma once

// [P4a] ЧИСТИЙ модуль (без Arduino / AsyncWebServer / ArduinoJson) — тестується на ПК (test/player_json_test.cpp):
//   1) збірка JSON відповіді GET /api/player з PlayerInfo у буфер фіксованого розміру;
//   2) СУВОРИЙ розбір тіл POST /api/player/{cmd,source,shuffle,repeat}: рівно один відомий ключ, дублікат ключа,
//      зайве поле, неправильний тип, невідоме значення відхиляються (ArduinoJson мовчки бере останній дублікат —
//      тому розбір власний).
// Контракт — docs/web_api.md §18.

#include <stddef.h>
#include <stdint.h>

#include "core/media_protocol.h"
#include "core/media_state.h"
#include "core/player_info.h"
#include "core/player_logic.h"

namespace player_json {

// ---------------------------------------------------------------------------------------------
// Імена для JSON (нижній регістр). Невідоме значення enum -> безпечне за замовчуванням
// (offline / none / idle / disconnected / off).
// ---------------------------------------------------------------------------------------------
const char* jsonLink(LinkState s);                 // offline | handshake | online | incompatible
const char* jsonSource(media_proto::Source s);     // none | bt | sd | usb  (у протоколі "off" -> тут "none")
const char* jsonState(media_proto::PlayState s);   // idle | scan | play | pause | stop
const char* jsonBt(media_proto::BtStatus s); // disconnected | connected | pairing
const char* jsonRepeat(uint8_t r);                 // 0 off | 1 one | 2 all

// ---------------------------------------------------------------------------------------------
// GET /api/player
// ---------------------------------------------------------------------------------------------
// Збирає JSON у out (cap байт, з '\0'). Повертає довжину без '\0' або 0, якщо навіть фіксована частина не
// вміщається (cap замалий). Рядки обрізаються по межі UTF-8-символу й не розривають екранування.
// active = вхід Player активний і пристрій не в standby. Поля, окрім active і link, непорожні лише коли
// active && link == Online; інакше нулі / порожні рядки. ageMs = nowMs - timeRxMs (uint32, безпечно при
// переповненні millis()), 0 якщо TIME ще не було.
size_t build(char* out, size_t cap, const PlayerInfo& p, bool active, uint32_t nowMs);

// ---------------------------------------------------------------------------------------------
// Розбір тіл команд
// ---------------------------------------------------------------------------------------------
enum class ParseErr : uint8_t { Ok, NoBody, InvalidJson, UnknownField, MissingField, InvalidValue };

struct ParseResult {
    ParseErr err;
    const char* field;  // літерал або nullptr: UnknownField -> "unknown", MissingField / InvalidValue -> ім'я ключа
};

// Код помилки для відповіді ("no_body", "invalid_json", "unknown_field", "missing_field", "invalid_value"); Ok -> nullptr.
const char* errorCode(ParseErr e);

// {"cmd":"prev"|"next"|"toggle"}
ParseResult parseCmd(const char* body, size_t len, player_logic::Cmd& out);
// {"source":"sd"|"usb"|"bt"}
ParseResult parseSource(const char* body, size_t len, media_proto::Source& out);
// {"value":true|false}
ParseResult parseShuffle(const char* body, size_t len, bool& out);
// {"value":"off"|"one"|"all"} -> 0 / 1 / 2
ParseResult parseRepeat(const char* body, size_t len, uint8_t& out);
// [P4c-a] {"value":"all"|"folder"} -> folderOut = false (SCOPE 0, весь носій) / true (SCOPE 1, лише папка)
ParseResult parseScope(const char* body, size_t len, bool& folderOut);

}  // namespace player_json
