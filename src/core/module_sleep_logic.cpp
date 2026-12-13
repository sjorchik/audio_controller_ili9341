#include "core/module_sleep_logic.h"

#include <string.h>

namespace module_sleep {

using media_proto::PlayState;
using media_proto::Source;

uint8_t codeFromSource(Source s) {
    switch (s) {
        case Source::Sd:  return 1;
        case Source::Usb: return 2;
        case Source::Bt:  return 3;
        default:          return 0;
    }
}

Source sourceFromCode(uint8_t code) {
    switch (code) {
        case 1: return Source::Sd;
        case 2: return Source::Usb;
        case 3: return Source::Bt;
        default: return Source::Off;
    }
}

void init(State& s) {
    memset(&s, 0, sizeof(s));
}

Result step(State& s, const Inputs& in, const Config& cfg) {
    Result r;
    r.action = Action::None;
    r.src = Source::Off;
    r.saveLast = false;
    r.newLast = 0;

    if (!in.online) {
        // Лінк не Online: рішення скидаються; після повернення лінку все виводиться з дзеркала заново.
        s.armed = false;
        s.offSent = false;
        s.wakeSent = false;
        s.wakePausePending = false;
        return r;
    }

    // Памʼять «останнього джерела»: лише sd / usb / bt; off її не перезаписує.
    uint8_t eff = in.lastSrc;
    const uint8_t seen = codeFromSource(in.mirrorSrc);
    if (seen != 0) {
        if (seen != in.lastSrc) {
            r.saveLast = true;
            r.newLast = seen;
        }
        eff = seen;
    }

    if (in.onPlayer) {
        s.armed = false;
        s.offSent = false;
        if (in.mirrorSrc == Source::Off) {
            if (!s.wakeSent && eff != 0) {
                r.action = Action::SrcWake;
                r.src = sourceFromCode(eff);
            }
        } else if (s.wakePausePending) {
            if (static_cast<uint32_t>(in.nowMs - s.wakeSentAt) > cfg.wakePauseWindowMs) {
                s.wakePausePending = false;
            } else if (in.mirrorPlay == PlayState::Play) {
                r.action = Action::Pause;
            }
        }
        return r;
    }

    // Не Player (інший вхід або standby): новий візит на Player знову дозволить пробудження.
    s.wakeSent = false;
    s.wakePausePending = false;

    if (in.mirrorSrc == Source::Off) {
        s.armed = false;
        s.offSent = false;
        return r;
    }

    const uint32_t d = in.standby ? cfg.sleepOnStandbyMs : cfg.sleepDelayMs;
    if (!s.armed) {
        s.armed = true;
        s.armedAt = in.nowMs;
        s.armedDelayMs = d;
        s.offSent = false;
    } else if (d < s.armedDelayMs) {
        s.armedDelayMs = d;   // вхід у standby скорочує очікування
    }
    if (static_cast<uint32_t>(in.nowMs - s.armedAt) >= s.armedDelayMs) {
        if (!s.offSent || static_cast<uint32_t>(in.nowMs - s.offSentAt) >= cfg.offRetryMs) {
            r.action = Action::SrcOff;
            r.src = Source::Off;
        }
    }
    return r;
}

void noteSent(State& s, Action a, bool ok, uint32_t nowMs, bool autostartOn) {
    if (!ok) {
        return;
    }
    switch (a) {
        case Action::SrcOff:
            s.offSent = true;
            s.offSentAt = nowMs;
            break;
        case Action::SrcWake:
            s.wakeSent = true;
            s.wakeSentAt = nowMs;
            s.wakePausePending = !autostartOn;
            break;
        case Action::Pause:
            s.wakePausePending = false;
            break;
        default:
            break;
    }
}

}  // namespace module_sleep
