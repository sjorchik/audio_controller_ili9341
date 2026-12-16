#pragma once

// [P16a] Евристична здогадка IR-протоколу за сирими тривалостями. ЧИСТІ функції: без Arduino / RMT / FreeRTOS,
// компілюються на ПК (test/ir_raw_guess_test.cpp). Допуск і номінали — config/ir_raw_dump_config.h.
//
// Угода про вхід: масив d[0..n-1] у мкс, що чергуються mark, space, mark, … (d[0] — ПЕРШИЙ mark кадру,
// тобто несуча присутня). Остання пауза кадру зливається зі спокоєм і в масиві відсутня.

#include <stddef.h>
#include <stdint.h>

namespace ir_raw {

enum class Proto : uint8_t {
    Unknown,
    Nec,         // лідер 9000/4500, 32 біти, ОБИДВІ пари байтів доповнюють одна одну (addr, ~addr, cmd, ~cmd)
    NecExt,      // таймінг NEC, 32 біти, але хоча б одна перевірка доповнення не виконується (16-бітна адреса тощо)
    NecRepeat,   // M9000, S2250, M560 — повтор при утриманні
    Samsung,
    Sirc12,
    Sirc15,
    Sirc20,
    Rc5,
    Rc6,
    Panasonic,
};

struct Guess {
    Proto proto = Proto::Unknown;
    uint32_t leaderMarkUs = 0;   // 0 — лідера немає (RC5) або не визначено
    uint32_t leaderSpaceUs = 0;
    uint16_t bits = 0;           // кількість інформаційних біт (для Unknown — пар після лідера)
    uint32_t bit0Us = 0;         // «дискримінуюча» тривалість біта 0 (середня): space у NEC / Samsung / Panasonic,
                                 // mark у SIRC, короткий інтервал у Manchester
    uint32_t bit1Us = 0;         // те саме для біта 1 (довша тривалість)
    uint32_t bitConstUs = 0;     // стала частина біта: mark у NEC / Samsung / Panasonic, space у SIRC; 0 у Manchester
    bool hasData = false;
    uint64_t data = 0;           // біти в порядку приймання: перший прийнятий біт = bit 0 (LSB)
};

// Основна функція. Для n == 0 повертає Unknown з нулями.
Guess guess(const uint32_t* d, size_t n);

const char* protoName(Proto p);

// "[IRRAW] guess=NEC leader=9000/4500 bits=32 bit0=560 bit1=1690 bitC=560 data=0xBA45FF00"
// Завжди завершує буфер нулем (якщо cap > 0). Повертає довжину рядка.
size_t formatGuess(char* buf, size_t cap, const Guess& g);

// "[IRRAW] n=67 idle=39500 M9000,S4500,M560,…" ; idleUs < 0 -> "idle=na"; truncated -> суфікс " TRUNC".
// Не виходить за межі буфера (при нестачі місця обрізає й додає "..."). Повертає довжину рядка.
size_t formatFrame(char* buf, size_t cap, const uint32_t* d, size_t n, int64_t idleUs, bool truncated);

// true, якщо кадр b повторює кадр a: однакова кількість інтервалів, кожен у межах допуску.
bool similarFrames(const uint32_t* a, size_t na, const uint32_t* b, size_t nb);

}  // namespace ir_raw
