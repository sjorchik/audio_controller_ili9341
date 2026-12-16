#pragma once

// [P16b] Константи декодера Panasonic (Kaseikyo 48 біт) і трекера повторів.
// Номінали й допуски — з вимірів P16a; kHoldStartMs — вибір планувальника, не вимір.
// Тривалості — мкс (суфікс Us), паузи трекера — мс (суфікс Ms).

#include <stddef.h>
#include <stdint.h>

namespace ir_panasonic_cfg {

// ---------------------------------------------------------------------------
// Формат кадру
// ---------------------------------------------------------------------------
constexpr size_t kFrameBytes     = 6;
constexpr size_t kFrameBits      = kFrameBytes * 8;
// Лідер (mark, space) + біти (mark, space) + кінцевий mark.
constexpr size_t kFrameIntervals = 2 + kFrameBits * 2 + 1;

// ---------------------------------------------------------------------------
// Таймінги
// ---------------------------------------------------------------------------
constexpr uint32_t kUnitUs                 = 432;
constexpr uint32_t kLeaderMarkUs           = 8 * kUnitUs;  // 3456
constexpr uint32_t kLeaderSpaceUs          = 4 * kUnitUs;  // 1728
constexpr uint32_t kLeaderTolerancePercent = 25;
constexpr uint32_t kMarkMinUs              = 250;
constexpr uint32_t kMarkMaxUs              = 700;
constexpr uint32_t kBitThresholdUs         = 2 * kUnitUs;  // space < порога -> 0, інакше 1
constexpr uint32_t kBit1MaxUs              = 2200;

// ---------------------------------------------------------------------------
// Повтори
// ---------------------------------------------------------------------------
// Кадр того ж коду не пізніше ніж за стільки мс від попереднього = те саме натискання.
constexpr uint32_t kRepeatMaxGapMs = 300;  // [P16c] період ≈133 мс: один втрачений кадр (≈266 мс) не дає press
// Від першого кадру натискання: раніше повтори ігноруються.
constexpr uint32_t kHoldStartMs    = 400;

// ---------------------------------------------------------------------------
// RMT RX у продакшені (ті самі значення, що в дампі P16a)
// ---------------------------------------------------------------------------
constexpr uint32_t kRxIdleThresholdUs = 12000;  // лідер 3,5 мс: поріг RC5 (4 мс) був на межі
constexpr size_t   kRxBufSymbols      = 128;    // кадр Panasonic = 50 символів

// ---------------------------------------------------------------------------
// Перевірки на етапі компіляції
// ---------------------------------------------------------------------------
static_assert(kFrameIntervals == 99, "Kaseikyo 48-bit frame is 99 intervals");
static_assert(kBitThresholdUs < kBit1MaxUs, "bit-1 space range is empty");
static_assert(kMarkMinUs < kMarkMaxUs, "mark range is empty");
static_assert(kRxBufSymbols * 2 > kFrameIntervals, "RX buffer too small for a frame");
static_assert(kRxIdleThresholdUs > kLeaderMarkUs * (100 + kLeaderTolerancePercent) / 100,
              "idle threshold must exceed the longest leader mark");
static_assert(kRxIdleThresholdUs <= 32000, "idle threshold exceeds RMT register range");

}  // namespace ir_panasonic_cfg
