#pragma once

// [P4a] Константи веб-API media-плеєра (GET /api/player, POST /api/player/cmd|source|shuffle|repeat).
// Лише числа; логіка — net/player_json.*, net/web_api_media.*.

#include <stddef.h>
#include <stdint.h>

namespace web_media_cfg {

// Буфер JSON відповіді GET /api/player (на стеку async_tcp на час одного запиту; байти разом з '\0').
// Фіксована частина (числа, enum-імена) <= ~330 Б; решта — рядки (artist / title / album / btName / errCode / fw).
// Реальні тексти (вже санітизовані в media_link: керувальні символи -> пробіл) після екранування ('"' і '\')
// займають <= 2 x (47 + 63 + 47 + 31 + 23 + 23) = 468 Б, тож вміщаються без обрізання. Патологічні (усі
// символи керувальні -> \u00XX) обрізаються по межі символу, JSON лишається валідним.
constexpr size_t kJsonBufBytes = 1024;

// Розбір тіла команд (net/player_json): буфери ключа й рядкового значення (разом з '\0'). Довші значення
// не можуть збігтися з жодним допустимим словом -> unknown_field / invalid_value.
constexpr size_t kKeyBytes = 16;
constexpr size_t kValueBytes = 16;

// Максимальна вкладеність об'єктів / масивів у значенні, яке ми пропускаємо (зайве поле); глибше -> invalid_json.
constexpr uint8_t kMaxNestDepth = 4;

// Макс. значення repeat за контрактом (REP,0|1|2).
constexpr uint8_t kRepeatMax = 2;

static_assert(kJsonBufBytes >= 768, "player JSON buffer too small for the fixed part + strings");
static_assert(kKeyBytes >= 8 && kValueBytes >= 8, "key/value buffers must hold the longest keyword");

}  // namespace web_media_cfg
