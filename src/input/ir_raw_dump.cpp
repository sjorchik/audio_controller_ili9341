#include "input/ir_raw_dump.h"

#if IR_RAW_DUMP

#include <Arduino.h>
#include <stdio.h>
#include <string.h>

#include "config/ir_config.h"
#include "config/ir_raw_dump_config.h"
#include "core/ir_raw_guess.h"
#include "driver/rmt_rx.h"

namespace ir_raw_dump {

namespace {

namespace cfg = ir_raw_dump_cfg;

// Статичні буфери (не на стеку задачі). ~4 КБ внутрішньої RAM лише в діагностичній збірці.
uint32_t gCur[cfg::kMaxIntervals];
size_t gCurN = 0;
bool gCurTrunc = false;
bool gPending = false;
int64_t gCurStartUs = 0;  // оцінка початку першого mark
int64_t gCurEndUs = 0;    // оцінка кінця останнього mark (= момент завершення прийому − поріг idle)

uint32_t gPrev[cfg::kMaxIntervals];
size_t gPrevN = 0;
bool gHavePrev = false;
int64_t gPrevStartUs = 0;
int64_t gPrevEndUs = 0;

char gLine[cfg::kMaxLineBytes];

}  // namespace

void capture(const void* symbols, size_t numSym, int64_t doneUs) {
    gPending = false;
    if (symbols == nullptr || numSym == 0) return;

    const rmt_symbol_word_t* sym = static_cast<const rmt_symbol_word_t*>(symbols);

    size_t n = 0;
    int lastLevel = -1;
    bool trunc = (numSym >= cfg::kMaxPairs);  // буфер заповнено повністю: кадр міг бути довшим
    bool ended = false;

    for (size_t i = 0; i < numSym && !ended; ++i) {
        for (int h = 0; h < 2; ++h) {
            const uint8_t level = h ? sym[i].level1 : sym[i].level0;
            const uint32_t dur = h ? sym[i].duration1 : sym[i].duration0;
            if (dur == 0) {  // маркер кінця
                ended = true;
                break;
            }
            if (n == 0 && level != ir_cfg::kMarkLevel) {  // кадр має починатися з mark; інакше вставляємо M0
                gCur[n++] = 0;
                lastLevel = ir_cfg::kMarkLevel;
            }
            if (n > 0 && lastLevel == level) {  // сусідні сегменти одного рівня зливаємо
                gCur[n - 1] += dur;
            } else {
                if (n >= cfg::kMaxIntervals) {
                    trunc = true;
                    ended = true;
                    break;
                }
                gCur[n++] = dur;
                lastLevel = level;
            }
        }
    }
    if (n == 0) return;

    uint64_t total = 0;
    for (size_t i = 0; i < n; ++i) total += gCur[i];

    gCurN = n;
    gCurTrunc = trunc;
    gCurEndUs = doneUs - static_cast<int64_t>(cfg::kIdleThresholdUs);
    gCurStartUs = gCurEndUs - static_cast<int64_t>(total);
    gPending = true;
}

void print() {
    if (!gPending) return;
    gPending = false;

    // Пауза перед цим кадром (від кінця попереднього до початку цього), мкс.
    int64_t idleUs = -1;
    int64_t dtUs = -1;  // період «початок -> початок», мкс
    if (gHavePrev) {
        idleUs = gCurStartUs - gPrevEndUs;
        if (idleUs < 0) idleUs = 0;
        dtUs = gCurStartUs - gPrevStartUs;
    }

    ir_raw::formatFrame(gLine, sizeof(gLine), gCur, gCurN, idleUs, gCurTrunc);
    Serial.println(gLine);

    const ir_raw::Guess g = ir_raw::guess(gCur, gCurN);
    ir_raw::formatGuess(gLine, sizeof(gLine), g);
    Serial.println(gLine);

    const bool similar = gHavePrev && ir_raw::similarFrames(gPrev, gPrevN, gCur, gCurN);
    const bool closeEnough = dtUs >= 0 && dtUs <= static_cast<int64_t>(cfg::kRepeatMaxGapMs) * 1000;
    if (g.proto == ir_raw::Proto::NecRepeat || (similar && closeEnough)) {
        if (dtUs >= 0) {
            snprintf(gLine, sizeof(gLine), "[IRRAW] repeat dt=%lums", static_cast<unsigned long>((dtUs + 500) / 1000));
        } else {
            snprintf(gLine, sizeof(gLine), "[IRRAW] repeat dt=na");
        }
        Serial.println(gLine);
    }

    memcpy(gPrev, gCur, gCurN * sizeof(gCur[0]));
    gPrevN = gCurN;
    gPrevStartUs = gCurStartUs;
    gPrevEndUs = gCurEndUs;
    gHavePrev = true;
}

}  // namespace ir_raw_dump

#endif  // IR_RAW_DUMP
