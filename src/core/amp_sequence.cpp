// [P12a] core/amp_sequence.cpp — чиста логіка послідовності підсилювача (див. amp_sequence.h).

#include "core/amp_sequence.h"

namespace amp_sequence {

uint8_t Machine::muteNow(uint32_t now) {
    if (!cfg_.muteEnabled || !muteRel_) {
        return 0;  // вже в мюті (або MUTE не використовується): нічого не міняємо й паузу не перезапускаємо
    }
    muteRel_ = false;
    readyTiming_ = false;
    settleActive_ = cfg_.muteSettleMs != 0;
    settleUntil_ = now + cfg_.muteSettleMs;
    return kEvMuteLow;
}

uint8_t Machine::requestOn(uint32_t now, const Inputs& in) {
    wanted_ = true;
    return tick(now, in);
}

uint8_t Machine::requestOff(uint32_t now) {
    uint8_t ev = muteNow(now);
    wanted_ = false;
    warming_ = false;
    readyTiming_ = false;
    uint32_t base = now;
    if (cfg_.muteEnabled && settleActive_ && !reached(now, settleUntil_)) {
        base = settleUntil_;  // пауза muteSettleMs ще не минула: рахуємо offDelay від її кінця
    }
    offAt_ = base + cfg_.offDelayMs;
    offForceAt_ = now + cfg_.offForceMs;
    if (static_cast<int32_t>(offAt_ - offForceAt_) > 0) {
        offForceAt_ = offAt_;  // страховка не може бути раніше за штатний момент
    }
    return ev;
}

uint8_t Machine::tick(uint32_t now, const Inputs& in) {
    uint8_t ev = 0;
    if (wanted_) {
        if (!stby_) {
            // Вмикаємо лише під ПІДТВЕРДЖЕНИМ цифровим мютом; MUTE на цей момент гарантовано 0 (інваріант 1).
            if (in.digitalMuted) {
                stby_ = true;
                warming_ = true;
                wakeUntil_ = now + cfg_.wakeMs;
                ev |= kEvStbyOn;
            }
        } else if (warming_ && reached(now, wakeUntil_)) {
            warming_ = false;
            ev |= kEvWarmDone;
        }
        // Зняття MUTE: STBY = 1, прогрів завершено, тракт готовий безперервно unmuteDelayMs.
        if (cfg_.muteEnabled && stby_ && !warming_ && !muteRel_) {
            if (in.trackReady) {
                if (!readyTiming_) {
                    readyTiming_ = true;
                    readySince_ = now;
                }
                if (reached(now, readySince_ + cfg_.unmuteDelayMs)) {
                    muteRel_ = true;
                    readyTiming_ = false;
                    ev |= kEvMuteHigh;
                }
            } else {
                readyTiming_ = false;
            }
        }
        return ev;
    }
    warming_ = false;
    readyTiming_ = false;
    if (stby_ && reached(now, offAt_) && (in.digitalMuted || reached(now, offForceAt_))) {
        if (cfg_.muteEnabled && muteRel_) {
            // Захист інваріанта 2 (у штатному ході requestOff() уже опустив MUTE): спершу MUTE, потім пауза.
            ev |= muteNow(now);
            offAt_ = now + cfg_.muteSettleMs;
            return ev;
        }
        stby_ = false;
        ev |= kEvStbyOff;
        if (!in.digitalMuted) {
            ev |= kEvForcedOff;
        }
    }
    return ev;
}

bool Machine::busy() const {
    if (wanted_) {
        return !stby_ || warming_ || readyTiming_;
    }
    return stby_;
}

}  // namespace amp_sequence
