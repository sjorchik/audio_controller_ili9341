// core/player_settings.cpp [P5a]: див. player_settings.h.

#include "core/player_settings.h"

#include <Arduino.h>
#include <Preferences.h>

#include <atomic>
#include <string.h>

#include "config/features.h"  // [P10a] PLAYER_DEBUG
#include "config/player_settings_config.h"
#include "core/media_link.h"

namespace cfg = player_settings_cfg;
using namespace player_settings;

namespace {

std::atomic<uint32_t> s_word{0};            // pack(Values); 0 = усе null
std::atomic<uint32_t> s_epoch{0};           // входів лінку в Online
#if PLAYER_DEBUG
std::atomic<uint8_t> s_lastSkip{0xFF};      // діагностика: що провайдер віддав ядру востаннє
#endif
std::atomic<bool> s_dirty{false};
std::atomic<uint32_t> s_changedMs{0};
bool s_begun = false;

// Провайдер початкових значень (задача media_link, під м'ютексом лінка): коротко, без блокувань.
bool initialProvider(MediaLinkCore::InitialValues& iv, void*) {
    s_epoch.fetch_add(1);
    InitialPlan plan = planInitial(unpack(s_word.load()));
#if FEATURE_MODULE_SLEEP
    // [P13a] AUTOSTART модуля завжди 0: автозапуск керує S3 (користувацьке значення лишається в NVS `mp`).
    plan.sendAutostart = true;
    plan.autostart = false;
    plan.any = true;
#endif
    if (!plan.any) {  // нічого не слати (null) — SHUF / REP / SCOPE S3 не зберігає
#if PLAYER_DEBUG
        s_lastSkip.store(0xFF);
#endif
        return false;
    }
    uint8_t skip = MediaLinkCore::InitialValues::kSkipShuf | MediaLinkCore::InitialValues::kSkipRep |
                   MediaLinkCore::InitialValues::kSkipScope;
    iv.shuffle = false;
    iv.repeat = 0;
    iv.scopeFolder = false;
    if (plan.sendAutostart) {
        iv.autostart = plan.autostart;
    } else {
        skip |= MediaLinkCore::InitialValues::kSkipAutostart;
    }
    if (plan.sendLvl[kBt]) iv.lvlBtDb = plan.lvl[kBt]; else skip |= MediaLinkCore::InitialValues::kSkipLvlBt;
    if (plan.sendLvl[kSd]) iv.lvlSdDb = plan.lvl[kSd]; else skip |= MediaLinkCore::InitialValues::kSkipLvlSd;
    if (plan.sendLvl[kUsb]) iv.lvlUsbDb = plan.lvl[kUsb]; else skip |= MediaLinkCore::InitialValues::kSkipLvlUsb;
    iv.skip = skip;
#if PLAYER_DEBUG
    s_lastSkip.store(skip);
#endif
    return true;
}

void loadFromNvs() {
    Preferences prefs;
    // Відкриваємо на запис: у режимі read-only відсутній namespace дає помилку на першому запуску.
    if (!prefs.begin(cfg::kNvsNamespace, false)) {
        Serial.println("[PSET] NVS open failed, settings not loaded");
        return;
    }
    uint8_t buf[cfg::kBlobBytes + 4];
    const size_t len = prefs.getBytesLength(cfg::kNvsKey);
    Values v = makeUnset();
    if (len == 0) {
        Serial.println("[PSET] no saved settings");
    } else if (len > sizeof(buf)) {
        Serial.printf("[PSET] saved settings ignored: bad size %u\n", static_cast<unsigned>(len));
    } else {
        prefs.getBytes(cfg::kNvsKey, buf, len);
        if (decodeBlob(buf, len, v)) {
            Serial.printf("[PSET] loaded: autostart=%d lvl sd=%d usb=%d bt=%d\n", static_cast<int>(v.autostart),
                          static_cast<int>(v.lvl[kSd]), static_cast<int>(v.lvl[kUsb]), static_cast<int>(v.lvl[kBt]));
        } else {
            Serial.println("[PSET] saved settings ignored: bad version / crc / values");
            v = makeUnset();
        }
    }
    prefs.end();
    s_word.store(pack(v));
}

}  // namespace

bool PlayerSettings::begin() {
    if (!s_begun) {
        s_begun = true;
        loadFromNvs();
    }
    MediaLink::setInitialValuesProvider(initialProvider, nullptr);
    return true;
}

Values PlayerSettings::get() {
    return unpack(s_word.load());
}

bool PlayerSettings::apply(const Partial& p) {
    bool changed = false;
    uint32_t cur = s_word.load();
    for (;;) {
        Values v = unpack(cur);
        changed = merge(v, p);
        if (!changed) return false;
        if (s_word.compare_exchange_weak(cur, pack(v))) break;
    }
    s_changedMs.store(millis());
    s_dirty.store(true);
    return true;
}

#if PLAYER_DEBUG
uint8_t PlayerSettings::lastInitialSkip() {
    return s_lastSkip.load();
}
#endif

uint32_t PlayerSettings::onlineEpoch() {
    return s_epoch.load();
}

bool PlayerSettings::flush() {
    if (!s_dirty.exchange(false)) return true;
    const Values v = unpack(s_word.load());
    uint8_t blob[cfg::kBlobBytes];
    encodeBlob(v, blob);
    Preferences prefs;
    if (!prefs.begin(cfg::kNvsNamespace, false)) {
        Serial.println("[PSET] NVS open failed, settings not saved");
        s_changedMs.store(millis());
        s_dirty.store(true);  // повтор після наступної затримки
        return false;
    }
    const size_t w = prefs.putBytes(cfg::kNvsKey, blob, sizeof(blob));
    prefs.end();
    if (w != sizeof(blob)) {
        Serial.printf("[PSET] NVS write failed (%u)\n", static_cast<unsigned>(w));
        s_changedMs.store(millis());
        s_dirty.store(true);
        return false;
    }
    Serial.printf("[PSET] saved: autostart=%d lvl sd=%d usb=%d bt=%d\n", static_cast<int>(v.autostart),
                  static_cast<int>(v.lvl[kSd]), static_cast<int>(v.lvl[kUsb]), static_cast<int>(v.lvl[kBt]));
    return true;
}

void PlayerSettings::flushIfDue(uint32_t nowMs) {
    if (!s_dirty.load()) return;
    if (static_cast<uint32_t>(nowMs - s_changedMs.load()) < cfg::kSaveDebounceMs) return;
    flush();
}
