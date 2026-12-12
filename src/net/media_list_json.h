#pragma once

// [P8a] ЧИСТИЙ модуль (без Arduino / AsyncWebServer / ArduinoJson) — тестується на ПК (test/media_list_native):
//   1) збірка JSON сторінки списку файлів і папок з media_list::MediaListCache у буфер фіксованого розміру;
//   2) суворий розбір query (offset, limit) і тіла POST /api/player/playfile {"index":N[,"id":M]};
//   3) дописування поля "cur" у готовий JSON GET /api/player (без зміни net/player_json.*).
// Контракт — docs/web_api.md §20. Індекси в API 0-базні.

#include <stddef.h>
#include <stdint.h>

#include "core/media_list.h"

namespace media_list_json {

// GET /api/player/list: {"id":N,"ready":b,"truncated":b,"total":N,"offset":N,"items":[{"i":N,"n":"..","f":N},...]}
// Записів може бути МЕНШЕ за limit (буфер повний): клієнт продовжує з offset + items.length. Поле "f" опускається, якщо
// папку не визначено. Повертає довжину без '\0' або 0, якщо cap замалий навіть для службової частини.
size_t buildList(char* out, size_t cap, const media_list::MediaListCache& c, uint32_t offset, uint32_t limit);

// GET /api/player/folders: {"id":N,"ready":b,"total":N,"offset":N,"folders":[{"i":N,"n":"..","from":N,"count":N,"d":N},...]}
// [P8f-b] "d" — глибина запису (0 = корінь «/»); записи йдуть у pre-order, count = 0 у кореня без файлів і проміжних папок.
size_t buildFolders(char* out, size_t cap, const media_list::MediaListCache& c, uint32_t offset, uint32_t limit);

// Дописує ,"cur":N перед завершальним '}' готового JSON-обʼєкта в buf (n — довжина, cap — розмір буфера). Повертає нову
// довжину; 0 — не вміщається / buf не закінчується на '}'.
size_t appendCur(char* buf, size_t cap, size_t n, int32_t cur);

// --- query ---
enum class QueryErr : uint8_t { Ok, OffsetInvalid, LimitInvalid };
// offsetStr / limitStr = nullptr -> параметр не задано (offset 0, limit = kWebDefaultLimit). Лише десяткові цифри; limit
// 1..kWebMaxLimit; offset до 4294967295 (поза межами списку -> порожня сторінка).
QueryErr parseQuery(const char* offsetStr, const char* limitStr, uint32_t& offset, uint32_t& limit);

// --- тіло play ---
enum class ParseErr : uint8_t { Ok, NoBody, InvalidJson, UnknownField, MissingField, InvalidValue, OutOfRange };
struct PlayParse {
    ParseErr err;
    const char* field;  // літерал: UnknownField -> "unknown"; MissingField / InvalidValue / OutOfRange -> ім'я ключа
};
const char* errorCode(ParseErr e);  // "no_body" | "invalid_json" | "unknown_field" | "missing_field" | "invalid_value" | "out_of_range"

// {"index":N} або {"index":N,"id":M}: N 0..65534 (ціле без знака; > 65534 -> out_of_range), M 1..65535 (0, дріб, мінус,
// рядок -> invalid_value). Зайвий ключ -> unknown_field; дублікат ключа / синтаксична помилка -> invalid_json.
PlayParse parsePlay(const char* body, size_t len, uint16_t& index, uint16_t& id, bool& hasId);

}  // namespace media_list_json

