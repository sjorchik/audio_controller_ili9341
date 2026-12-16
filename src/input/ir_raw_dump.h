#pragma once

// [P16a] Сирий дамп IR-кадрів у Serial (діагностика). Увесь модуль існує лише при IR_RAW_DUMP = 1
// (config/ir_raw_dump_config.h); при 0 препроцесор вилучає і цей інтерфейс, і виклики в input/ir_rc5.cpp.
// Викликати ТІЛЬКИ із задачі приймання IR (ir_rc5.cpp), не з колбека RMT.

#include <stddef.h>
#include <stdint.h>

#include "config/ir_raw_dump_config.h"

#if IR_RAW_DUMP

namespace ir_raw_dump {

// Копіює прийнятий кадр (масив rmt_symbol_word_t, numSym штук) у внутрішній буфер інтервалів.
// doneUs — esp_timer_get_time(), узятий у колбеку RMT у момент завершення прийому (кінець кадру + поріг idle).
// Після повернення буфер RMT можна використовувати знову (повторно армувати прийом).
void capture(const void* symbols, size_t numSym, int64_t doneUs);

// Друкує "[IRRAW] n=…", "[IRRAW] guess=…" і, за потреби, "[IRRAW] repeat dt=…ms" для кадру з останнього capture().
// Може блокуватися на Serial: викликати ПІСЛЯ повторного армування RMT.
void print();

}  // namespace ir_raw_dump

#endif  // IR_RAW_DUMP
