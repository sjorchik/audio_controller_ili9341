#pragma once

// [P12a] Чиста логіка послідовності підсилювача (STBY + апаратний MUTE). Без Arduino.h / FreeRTOS:
// тестується на ПК (test/amp_sequence_test.cpp). Піни ставить audio/amp_standby, час і входи дає AppController.
//
// Піни (рівні логічні): stbyRun (true = підсилювач працює), muteReleased (true = мют знято, підсилювач грає).
// Інваріанти (гарантує сама машина, не викликач):
//   1. muteReleased == true  =>  stbyRun == true   (MUTE не знімається, поки STBY = 0);
//   2. STBY падає 1 -> 0 лише при muteReleased == false (MUTE завжди опускається РАНІШЕ й витримує kMuteSettleMs);
//   3. STBY піднімається лише при muteReleased == false.
// Послідовності:
//   вхід у standby : muteNow() -> пауза muteSettleMs -> (наявні кроки зупинки) -> пауза offDelayMs -> STBY = 0
//   вихід зі standby: STBY = 1 (під цифровим мютом) -> прогрів wakeMs -> trackReady тримається unmuteDelayMs -> MUTE знято
// При Config::muteEnabled == false машина поводиться ТОЧНО як стара логіка P23c (лише STBY), MUTE-подій немає.

#include <stdint.h>

namespace amp_sequence {

struct Config {
    uint32_t wakeMs;         // прогрів після STBY = 1
    uint32_t offDelayMs;     // пауза між кроками зупинки й STBY = 0
    uint32_t offForceMs;     // STBY = 0 не пізніше цього часу від requestOff(), навіть без підтвердженого цифрового мюту
    uint32_t muteSettleMs;   // MUTE = 0 -> пауза до наступних кроків / STBY = 0
    uint32_t unmuteDelayMs;  // trackReady безперервно -> MUTE знімається
    bool muteEnabled;        // FEATURE_AMP_MUTE
};

struct Inputs {
    bool digitalMuted;  // цифровий мют виставлено (s_hwMute в AppController)
    bool trackReady;    // тракт готовий: ЦАП розмючений (XSMT HIGH) / прохід Active
};

// Біти подій, які машина повертає; викликач ставить піни в порядку: MuteLow, StbyOff, StbyOn, MuteHigh.
constexpr uint8_t kEvStbyOn = 1;
constexpr uint8_t kEvStbyOff = 2;
constexpr uint8_t kEvMuteLow = 4;
constexpr uint8_t kEvMuteHigh = 8;
constexpr uint8_t kEvWarmDone = 16;
constexpr uint8_t kEvForcedOff = 32;  // STBY = 0 без підтвердженого цифрового мюту (страховка)

// Різниця беззнакових міток часу з переходом через 2^32.
inline bool reached(uint32_t now, uint32_t t) {
    return static_cast<int32_t>(now - t) >= 0;
}

class Machine {
public:
    explicit Machine(const Config& c) : cfg_(c) {}

    // Підсилювач потрібен. Повторне вмикання, поки STBY ще 1, скасовує вимкнення БЕЗ прогріву.
    uint8_t requestOn(uint32_t now, const Inputs& in);
    // Підсилювач більше не потрібен: MUTE = 0 негайно, STBY = 0 через (залишок muteSettle) + offDelay.
    uint8_t requestOff(uint32_t now);
    // Лише апаратний MUTE = 0 негайно (на самому початку standby / перезапуску, до решти кроків).
    uint8_t muteNow(uint32_t now);
    // Періодично (tickLocked). Рухає STBY вгору / вниз і знімає MUTE.
    uint8_t tick(uint32_t now, const Inputs& in);

    bool stbyRun() const { return stby_; }
    bool muteReleased() const { return muteRel_; }
    bool wanted() const { return wanted_; }
    // Settle може завершитись (стара семантика ampReady()): підсилювач не потрібен або прогрітий.
    bool ready() const { return !wanted_ || (stby_ && !warming_); }
    // Є що чекати: прогрів / відлік зняття MUTE / падіння STBY (активний період опитування задачі).
    bool busy() const;

private:
    Config cfg_;
    bool wanted_ = false;
    bool stby_ = false;
    bool muteRel_ = false;
    bool warming_ = false;
    uint32_t wakeUntil_ = 0;
    uint32_t offAt_ = 0;
    uint32_t offForceAt_ = 0;
    bool settleActive_ = false;  // після MUTE = 0 ще йде пауза muteSettleMs
    uint32_t settleUntil_ = 0;
    bool readyTiming_ = false;   // trackReady безперервно від readySince_
    uint32_t readySince_ = 0;
};

}  // namespace amp_sequence
