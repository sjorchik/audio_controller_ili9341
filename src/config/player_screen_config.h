#pragma once

// [P3] Розкладка й параметри екрана Player (вхід Player, link == Online) на основному екрані 320×240.
// Координати верху екрана (смуга стану, годинник, погода) і слотів «тег джерела / назва / рядок треку / VU» беруться
// з screens_cfg::main_layout (ml::) і тут НЕ дублюються: Player займає ті самі слоти, що радіо:
//   тег (Tiny, y = kTagY)      : ліворуч «SD» / «USB» / «BT <імʼя>», праворуч смуга піктограм і «n / N»;
//   назва треку (XLarge)       : слот назви станції (marquee);
//   виконавець (Small)         : слот рядка треку (marquee) або на kErrShowMs — короткий текст помилки модуля;
//   смуга прогресу + «мм:сс»   : на місці VU (смуга ml::kVuLY .. ml::kVuLY + ml::kVuBandH);
//   «Vol» і мʼют               : як на радіо (ml::kVolY, ml::kVolMuteIcon*).
// VU на Player не малюється (рішення власника 2026-12-03). Тексти — config/ua_text_config.h.
// Піктограми — ASCII-арт у ui/player_view.cpp (kGlyphBoxW × kGlyphBoxH, малюються рядками fillRect).

#include <stddef.h>
#include <stdint.h>

#include "config/display_config.h"
#include "config/screens_config.h"

namespace player_screen_cfg {

namespace ml = screens_cfg::main_layout;

// --- Параметри логіки (див. ui/player_view.h) ---
constexpr uint32_t kErrShowMs         = 3000;   // скільки показувати текст помилки на місці виконавця
constexpr uint32_t kMaxExtrapolateMs  = 3000;   // стеля екстраполяції позиції між TIME (модуль «зникає» через 3 с)
constexpr uint32_t kTimeStaleMs       = 2500;   // у Play без TIME довше за це (TIME іде раз на 1 с) — час ховається
constexpr uint32_t kBackJitterSec     = 2;      // «відскок» позиції назад не більше ніж на стільки секунд ігнорується

// --- Статичні буфери (display-задача; стек екрана не збільшуємо) ---
constexpr size_t kTagBufBytes   = 56;   // «BT » + імʼя ≤ 47 байт + '\0'
constexpr size_t kCountBufBytes = 16;   // «65535 / 65535»
constexpr size_t kTimeBufBytes  = 12;   // «99999:59»

// --- Рядок тега: смуга піктограм (слот 0 = мʼют, як на радіо; зліва від нього repeat, shuffle, стан) ---
constexpr int16_t kGlyphBoxW = 16;   // = player_view::kGlyphW (звіряє static_assert у screens.cpp)
constexpr int16_t kGlyphBoxH = 14;   // = player_view::kGlyphH
constexpr int16_t kSlotW     = display_cfg::kIconSize;   // слот мʼюту 24 px; піктограма центрується в слоті
constexpr int16_t kSlotPitch = ml::kIconStripPitch;      // 28
constexpr uint8_t kSlotRepeat  = 1;
constexpr uint8_t kSlotShuffle = 2;
constexpr uint8_t kSlotState   = 3;   // ▶ / ❚❚ / ■ / «...» (скан)

constexpr int16_t slotX(uint8_t slot) {
    return static_cast<int16_t>(ml::kVolMuteIconX - slot * kSlotPitch);
}
constexpr int16_t glyphX(uint8_t slot) {
    return static_cast<int16_t>(slotX(slot) + (kSlotW - kGlyphBoxW) / 2);
}
constexpr int16_t kIconY = ml::kTagY - 1;   // верх піктограм (Tiny-рядок тега 14 px)

constexpr int16_t kTagGap      = 6;                                   // між текстом тега / «n / N» і піктограмами
constexpr int16_t kCountRight  = glyphX(kSlotState) - kTagGap;        // правий край «n / N» (і тега, якщо «n / N» немає)

// --- Смуга прогресу на місці VU ---
constexpr int16_t kProgX      = ml::kSideMargin;                      // 8
constexpr int16_t kProgRight  = ml::kVuBarX + ml::kVuUsedW;           // до початку групи «Vol» (ml::kVuBarX + ml::kVuUsedW)
constexpr int16_t kProgW      = kProgRight - kProgX;
constexpr int16_t kProgBarY   = ml::kVuLY + 6;
constexpr int16_t kProgBarH   = 10;
constexpr int16_t kProgTimeY  = kProgBarY + kProgBarH + 5;            // рядок «мм:сс» (Small)
constexpr int16_t kScanTextY  = ml::kVuLY + (ml::kVuBandH - display_cfg::kFontSmallPx) / 2;   // «Сканування...»

// Невідомий час (даних ще немає): ASCII, як і решта тексту смуги.
constexpr const char* kTimeUnknown = "--:--";

// --- Кольори (палітра основного екрана) ---
constexpr uint16_t kColorIconOn     = ml::kColorTag;                          // shuffle / repeat увімкнено
constexpr uint16_t kColorIconOff    = display_cfg::rgb565(60, 64, 76);        // вимкнено — приглушено
constexpr uint16_t kColorStatePlay  = ml::kColorVuGreen;
constexpr uint16_t kColorStatePause = ml::kColorAmber;
constexpr uint16_t kColorStateStop  = screens_cfg::kColorDim;
constexpr uint16_t kColorStateScan  = ml::kColorAmber;
constexpr uint16_t kColorCount      = screens_cfg::kColorTrack;               // «n / N»
constexpr uint16_t kColorBarTrack   = display_cfg::rgb565(40, 44, 54);
constexpr uint16_t kColorBarFill    = ml::kColorVuGreen;                      // смуга прогресу (було синя, як тег)
constexpr uint16_t kColorBarFillDim = display_cfg::rgb565(35, 105, 55);        // пауза
constexpr uint16_t kColorTime       = screens_cfg::kColorTrack;
constexpr uint16_t kColorTimeDim    = screens_cfg::kColorDim;                 // пауза
constexpr uint16_t kColorScan       = ml::kColorAmber;

static_assert(kIconY >= ml::kDividerY + 1 && kIconY + kGlyphBoxH <= ml::kStationY,
              "glyph strip must sit between the divider and the title row");
static_assert(glyphX(kSlotState) > ml::kSideMargin + 80, "tag text region too narrow");
static_assert(glyphX(kSlotRepeat) + kGlyphBoxW <= ml::kVolMuteIconX, "repeat glyph overlaps the mute slot");
static_assert(kProgW >= 120 && kProgRight <= ml::kVuBarX + ml::kVuUsedW, "progress bar must stay left of the Vol group");
static_assert(kProgBarY >= ml::kVuLY && kProgTimeY + display_cfg::kFontSmallPx <= ml::kVuLY + ml::kVuBandH,
              "progress block must fit the VU band (rows pushed on every tick)");
static_assert(kScanTextY >= ml::kVuLY && kScanTextY + display_cfg::kFontSmallPx <= ml::kVuLY + ml::kVuBandH,
              "scan text must fit the VU band");
static_assert(kErrShowMs > 0 && kMaxExtrapolateMs >= 1000 && kTimeStaleMs >= 1500, "player timing out of range");
static_assert(kTagBufBytes >= 52 && kCountBufBytes >= 14 && kTimeBufBytes >= 9, "player buffers too small");

}  // namespace player_screen_cfg
