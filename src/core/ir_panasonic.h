#pragma once

// [P16b] Чистий декодер Panasonic (Kaseikyo 48 біт): без Arduino / RMT / FreeRTOS,
// компілюється на ПК (test/ir_panasonic_test.cpp). Константи — config/ir_panasonic_config.h.
//
// Вхід: intervalsUs[0..count-1] у мкс, що чергуються mark, space, …; [0] — mark лідера.

#include <stddef.h>
#include <stdint.h>

#include "config/ir_panasonic_config.h"

namespace ir_panasonic {

enum class Status : uint8_t {
    Ok,
    BadLength,
    BadLeader,
    BadMark,
    BadBit,
    BadChecksum,
};

struct Frame {
    uint8_t bytes[ir_panasonic_cfg::kFrameBytes];  // у порядку приймання
    uint64_t code48;                               // b0 | b1 << 8 | … | b5 << 40
    uint8_t cmd;                                   // bytes[4]
};

// out змінюється лише при Status::Ok. nullptr -> BadLength.
Status decode(const uint16_t* intervalsUs, size_t count, Frame& out);

}  // namespace ir_panasonic
