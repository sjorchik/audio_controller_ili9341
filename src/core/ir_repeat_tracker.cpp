#include "core/ir_repeat_tracker.h"

#include "config/ir_panasonic_config.h"

namespace ir_repeat {

Event Tracker::feed(uint64_t code, uint32_t nowMs) {
    const bool same = have_ && code == code_ && (nowMs - lastMs_) <= ir_panasonic_cfg::kRepeatMaxGapMs;
    have_ = true;
    code_ = code;
    lastMs_ = nowMs;
    if (!same) {
        pressStartMs_ = nowMs;
        return Event::Press;
    }
    return (nowMs - pressStartMs_) >= ir_panasonic_cfg::kHoldStartMs ? Event::Repeat : Event::Ignore;
}

}  // namespace ir_repeat
