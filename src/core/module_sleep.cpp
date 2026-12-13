#include "core/module_sleep.h"

#if FEATURE_MODULE_SLEEP

#include <Arduino.h>
#include <Preferences.h>

#include <string.h>

#include "config/module_sleep_config.h"
#include "config/player_settings_config.h"
#include "core/media_link.h"
#include "core/module_sleep_logic.h"

namespace {

module_sleep::State s_st;
uint8_t s_last = 0;
bool s_inited = false;

const module_sleep::Config kCfg = {module_sleep_cfg::kSleepDelayMs, module_sleep_cfg::kSleepOnStandbyMs,
                                   module_sleep_cfg::kOffRetryMs, module_sleep_cfg::kWakePauseWindowMs};

void saveLast(uint8_t code) {
    Preferences p;
    if (p.begin(player_settings_cfg::kNvsNamespace, false)) {
        p.putUChar(module_sleep_cfg::kNvsKeyLastSrc, code);
        p.end();
    }
}

}  // namespace

void ModuleSleep::begin() {
    if (s_inited) {
        return;
    }
    s_inited = true;
    module_sleep::init(s_st);
    Preferences p;
    if (p.begin(player_settings_cfg::kNvsNamespace, true)) {
        s_last = p.getUChar(module_sleep_cfg::kNvsKeyLastSrc, 0);
        p.end();
    }
    if (s_last > 3) {
        s_last = 0;
    }
    Serial.printf("[SLEEP] last source code=%u\n", static_cast<unsigned>(s_last));
}

uint8_t ModuleSleep::lastSourceCode() {
    return s_last;
}

void ModuleSleep::tick(uint32_t nowMs, bool online, bool onPlayer, bool standby, bool autostartOn, const MediaState& ms) {
    if (!s_inited) {
        begin();
    }
    module_sleep::Inputs in;
    in.nowMs = nowMs;
    in.online = online;
    in.onPlayer = onPlayer;
    in.standby = standby;
    in.mirrorSrc = ms.source;
    in.mirrorPlay = ms.play;
    in.lastSrc = s_last;
    const module_sleep::Result r = module_sleep::step(s_st, in, kCfg);
    if (r.saveLast) {
        s_last = r.newLast;
        saveLast(s_last);
        Serial.printf("[SLEEP] last source -> %u\n", static_cast<unsigned>(s_last));
    }
    bool ok = false;
    switch (r.action) {
        case module_sleep::Action::SrcOff:
            ok = MediaLink::selectSource(media_proto::Source::Off);
            Serial.printf("[SLEEP] SRC,off (%s)\n", ok ? "sent" : "not queued");
            break;
        case module_sleep::Action::SrcWake:
            ok = MediaLink::selectSource(r.src);
            Serial.printf("[SLEEP] wake SRC,%s (%s)\n", media_proto::sourceName(r.src), ok ? "sent" : "not queued");
            break;
        case module_sleep::Action::Pause:
            ok = MediaLink::pause();
            Serial.printf("[SLEEP] pause after wake (%s)\n", ok ? "sent" : "not queued");
            break;
        default:
            return;
    }
    module_sleep::noteSent(s_st, r.action, ok, nowMs, autostartOn);
}

#else

void ModuleSleep::begin() {}
uint8_t ModuleSleep::lastSourceCode() { return 0; }
void ModuleSleep::tick(uint32_t, bool, bool, bool, bool, const MediaState&) {}

#endif
