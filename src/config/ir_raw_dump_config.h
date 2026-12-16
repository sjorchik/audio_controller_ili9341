#pragma once

// [P16a] Константи діагностики «сирий IR-дамп» (input/ir_raw_dump, core/ir_raw_guess).
// Усі часові значення — мкс (µs), якщо в імені не вказано інше.
// ЛИШЕ ДІАГНОСТИКА: поведінка пристрою не змінюється, декодер нового протоколу тут НЕ реалізується.

#include <stddef.h>
#include <stdint.h>

// 1 — у Serial друкується кожен прийнятий IR-кадр у сирому вигляді (рядки "[IRRAW] ..."), а RMT RX
//     працює з розширеними межами (див. kIdleThresholdUs / kMaxPairs). 0 (РЕЛІЗ) — увесь код дампу
//     вилучається препроцесором, RMT-конфігурація ТОЧНО як до P16a.
#define IR_RAW_DUMP 0

namespace ir_raw_dump_cfg {

// ---------------------------------------------------------------------------
// Буфери й RMT (діють лише при IR_RAW_DUMP = 1)
// ---------------------------------------------------------------------------
// Ліміт символів RMT (пар mark / space) на кадр; = розмір буфера прийому. Панасонік ≈ 50 пар, довгі
// протоколи ≈ 100. Буфер більший за апаратний блок (48) покладається на ping-pong драйвера RMT (IDF 5.x).
constexpr size_t kMaxPairs     = 128;
constexpr size_t kMaxIntervals = kMaxPairs * 2;

// Розмір статичного буфера рядка "[IRRAW] n=... M…,S…,…" (найгірше ≈ 7 байт на інтервал + заголовок).
constexpr size_t kMaxLineBytes = 2048;

// Кадр завершено, якщо рівень не змінюється так довго, мкс. Має бути БІЛЬШИМ за найдовший імпульс
// усередині кадру (лідер NEC: mark 9000 мкс), але МЕНШИМ за паузу між кадрами (SIRC20 у найгіршому
// випадку ≈ 6–7 мс — такі кадри можуть злитися в один; тоді в дампі видно довгий S між ними).
constexpr uint32_t kIdleThresholdUs = 12000;

// ---------------------------------------------------------------------------
// Евристика протоколу (core/ir_raw_guess)
// ---------------------------------------------------------------------------
// Допуск на тривалість відносно номіналу, ±%. VS1838B «плаває» на 10–20 %.
constexpr uint32_t kTolerancePercent = 25;

// Максимальний інтервал між кадрами, мс, щоб «схожий на попередній» кадр вважався повтором (утриманням).
constexpr uint32_t kRepeatMaxGapMs = 300;

// Узагальнений розбір невідомого протоколу: перший mark не менший за це значення = «є лідер».
constexpr uint32_t kGenericLeaderMinUs = 1500;

// NEC (Samsung і NEC діляться таймінгом біта). Біт: mark 560, space 560 (0) або 1690 (1); 32 біти, LSB першим.
constexpr uint32_t kNecLeaderMarkUs   = 9000;
constexpr uint32_t kNecLeaderSpaceUs  = 4500;
constexpr uint32_t kNecRepeatSpaceUs  = 2250;   // повтор NEC: M9000, S2250, M560
constexpr uint32_t kNecBitMarkUs      = 560;
constexpr uint32_t kNecSpace0Us       = 560;
constexpr uint32_t kNecSpace1Us       = 1690;
constexpr uint16_t kNecBits           = 32;

// Samsung (Samsung32): лідер 4500 / 4500, біти як у NEC, 32 біти.
constexpr uint32_t kSamsungLeaderMarkUs  = 4500;
constexpr uint32_t kSamsungLeaderSpaceUs = 4500;
constexpr uint16_t kSamsungBits          = 32;

// Panasonic (Kaseikyo, одиниця 432 мкс): лідер 3456 / 1728; біт: mark 432, space 432 (0) або 1296 (1); 48 біт.
constexpr uint32_t kPanasonicLeaderMarkUs  = 3456;
constexpr uint32_t kPanasonicLeaderSpaceUs = 1728;
constexpr uint32_t kPanasonicBitMarkUs     = 432;
constexpr uint32_t kPanasonicSpace0Us      = 432;
constexpr uint32_t kPanasonicSpace1Us      = 1296;
constexpr uint16_t kPanasonicBits          = 48;

// Sony SIRC: старт mark 2400 + space 600; біт: mark 600 (0) або 1200 (1) + space 600; 12 / 15 / 20 біт, LSB першим.
// Остання пауза кадру не видна (зливається зі спокоєм), тому кадр закінчується mark.
constexpr uint32_t kSircLeaderMarkUs = 2400;
constexpr uint32_t kSircLeaderSpaceUs = 600;
constexpr uint32_t kSircMark0Us      = 600;
constexpr uint32_t kSircMark1Us      = 1200;
constexpr uint32_t kSircSpaceUs      = 600;
constexpr uint16_t kSircBits12       = 12;
constexpr uint16_t kSircBits15       = 15;
constexpr uint16_t kSircBits20       = 20;

// RC5 (Manchester): півбіт 889, повний біт 1778; 14 біт = 28 півбітів. Перший півбіт (space) і останній
// (space) у записі відсутні, тому сума півбітів у кадрі = 26 або 27.
constexpr uint32_t kRc5HalfBitUs   = 889;
constexpr uint32_t kRc5MinHalves   = 26;
constexpr uint32_t kRc5MaxHalves   = 27;
constexpr uint16_t kRc5Bits        = 14;

// RC6 (Manchester, одиниця 444): лідер mark 2666 + space 889; далі кратні 444. Евристика: РЕЖИМ 0 ≈ 42–44
// одиниці; приймаємо ширший діапазон, бо варіанти RC6 довші.
constexpr uint32_t kRc6LeaderMarkUs  = 2666;
constexpr uint32_t kRc6LeaderSpaceUs = 889;
constexpr uint32_t kRc6UnitUs        = 444;
constexpr uint32_t kRc6MaxMultiple   = 6;
constexpr uint32_t kRc6MinUnits      = 30;
constexpr uint32_t kRc6MaxUnits      = 80;

// ---------------------------------------------------------------------------
// Перевірки на етапі компіляції
// ---------------------------------------------------------------------------
static_assert(kMaxPairs >= 100, "frame buffer must hold >= 100 mark/space pairs");
static_assert(kMaxIntervals == kMaxPairs * 2, "interval count must be pairs * 2");
static_assert(kMaxLineBytes >= 64 + kMaxIntervals * 7 + 16, "line buffer too small for kMaxIntervals");
static_assert(kIdleThresholdUs > kNecLeaderMarkUs * (100 + 15) / 100,
              "idle threshold must exceed the NEC leader mark with some margin");
static_assert(kIdleThresholdUs <= 32000, "idle threshold exceeds RMT register range");
static_assert(kTolerancePercent > 0 && kTolerancePercent < 33, "tolerance must keep 1x and 2x ranges apart");
static_assert(kNecBits == 32 && kSamsungBits == 32 && kPanasonicBits == 48, "bit counts must fit uint64 data");
static_assert(kRc5MinHalves <= kRc5MaxHalves, "RC5 half-bit range inverted");

}  // namespace ir_raw_dump_cfg
