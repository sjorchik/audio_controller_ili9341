// ПК-тест [P12a]. Із кореня проєкту:
//   g++ -std=c++17 -Wall -Wextra -I src test/amp_sequence_test.cpp src/core/amp_sequence.cpp -o amp_sequence_test
// Перевіряє чисту логіку core/amp_sequence: порядок і затримки входу / виходу зі standby, інваріанти MUTE / STBY,
// ідентичність старій логіці P23c при muteEnabled == false, перехід лічильника мс через 2^32.
#include <stdint.h>
#include <stdio.h>

#include <random>

#include "core/amp_sequence.h"

using namespace amp_sequence;

static int g_checks = 0;
#define CHECK(x)                                                         \
    do {                                                                 \
        ++g_checks;                                                      \
        if (!(x)) {                                                      \
            printf("FAIL line %d: %s\n", __LINE__, #x);                  \
            return 1;                                                    \
        }                                                                \
    } while (0)

// Значення за замовчуванням з config/amp_config.h (тест не залежить від конфігу збірки).
static Config cfg(bool mute) { return Config{400, 200, 1500, 60, 150, mute}; }

// ---------------------------------------------------------------------------
// Еталон: СТАРА логіка P23c (app_controller.cpp ampService / ampRequestOn / ampRequestOff / ampReady / ampBusy).
// ---------------------------------------------------------------------------
struct OldModel {
    Config c;
    bool wanted = false, waking = false, run = false;
    uint32_t wakeUntil = 0, offAt = 0, offForceAt = 0;
    void service(uint32_t now, bool hwMute) {
        if (wanted) {
            if (!run) {
                if (hwMute) {
                    run = true;
                    waking = true;
                    wakeUntil = now + c.wakeMs;
                }
            } else if (waking && reached(now, wakeUntil)) {
                waking = false;
            }
            return;
        }
        waking = false;
        if (run && reached(now, offAt) && (hwMute || reached(now, offForceAt))) run = false;
    }
    void on(uint32_t now, bool hwMute) { wanted = true; service(now, hwMute); }
    void off(uint32_t now) {
        wanted = false;
        waking = false;
        offAt = now + c.offDelayMs;
        offForceAt = now + c.offForceMs;
    }
    bool ready() const { return !wanted || (run && !waking); }
    bool busy() const { return wanted ? (!run || waking) : run; }
};

// Виставляє піни за подіями так, як це робить AppController::ampApply; перевіряє інваріанти на КОЖНОМУ записі.
struct Pins {
    bool stby = false, mute = false;  // mute = true: знято
    bool ok = true;
    void apply(uint8_t ev) {
        if (ev & kEvMuteLow) mute = false;
        if (ev & kEvStbyOff) {
            if (mute) ok = false;  // STBY не падає при знятому MUTE
            stby = false;
        }
        if (ev & kEvStbyOn) {
            if (mute) ok = false;  // STBY піднімається лише при MUTE = 0
            stby = true;
        }
        if (ev & kEvMuteHigh) {
            if (!stby) ok = false;  // MUTE не знімається при STBY = 0
            mute = true;
        }
        if (mute && !stby) ok = false;
    }
};

static int testScenarioStandbyEntry() {
    Machine m(cfg(true));
    Pins p;
    const Inputs idle{true, false};
    // Вмикання: STBY = 1 одразу (під цифровим мютом), MUTE лишається 0, прогрів 400 мс.
    uint8_t ev = m.requestOn(1000, idle);
    p.apply(ev);
    CHECK(ev == kEvStbyOn && p.stby && !p.mute);
    CHECK(m.busy() && !m.ready());
    p.apply(m.tick(1399, Inputs{true, true}));
    CHECK(!p.mute && !m.ready());  // прогрів іще йде: MUTE не знімається, навіть якщо тракт «готовий»
    ev = m.tick(1400, Inputs{true, true});
    p.apply(ev);
    CHECK((ev & kEvWarmDone) && m.ready() && !p.mute);
    // trackReady безперервно 150 мс (відлік від 1400): знімається рівно на 1550, не раніше.
    p.apply(m.tick(1549, Inputs{true, true}));
    CHECK(!p.mute && m.busy());  // відлік іде -> активний період опитування
    ev = m.tick(1550, Inputs{false, true});
    p.apply(ev);
    CHECK(ev == kEvMuteHigh && p.mute && p.stby && !m.busy());
    // Вхід у standby: MUTE = 0 негайно (t = 5000), а підсилювач ще працює.
    ev = m.muteNow(5000);
    p.apply(ev);
    CHECK(ev == kEvMuteLow && !p.mute && p.stby);
    CHECK(m.muteNow(5001) == 0);  // повторно — нічого, паузу не перезапускає
    // Наявні кроки зупинки забрали 10 мс: requestOff у t = 5010 -> offAt = max(5000 + 60, 5010) + 200 = 5260.
    CHECK(m.requestOff(5010) == 0);
    CHECK(m.busy());
    p.apply(m.tick(5259, Inputs{true, false}));
    CHECK(p.stby);
    ev = m.tick(5260, Inputs{true, false});
    p.apply(ev);
    CHECK(ev == kEvStbyOff && !p.stby && !p.mute && !m.busy());
    // Якщо кроки зупинки забрали довше за kMuteSettleMs (радіо чекає згасання ≈ 60 мс): offAt = now + 200.
    m = Machine(cfg(true));
    p = Pins{};
    p.apply(m.requestOn(0, idle));
    p.apply(m.tick(400, Inputs{true, true}));
    p.apply(m.tick(550, Inputs{true, true}));
    CHECK(p.mute);
    p.apply(m.muteNow(10000));
    p.apply(m.requestOff(10100));  // 100 мс після MUTE = 0 > 60
    p.apply(m.tick(10299, Inputs{true, false}));
    CHECK(p.stby);
    p.apply(m.tick(10300, Inputs{true, false}));
    CHECK(!p.stby && p.ok);
    // requestOff без попереднього muteNow сам опускає MUTE і рахує паузу від себе: offAt = 20000 + 60 + 200.
    m = Machine(cfg(true));
    p = Pins{};
    p.apply(m.requestOn(0, idle));
    p.apply(m.tick(400, Inputs{true, true}));
    p.apply(m.tick(550, Inputs{true, true}));
    CHECK(p.mute);
    uint8_t e2 = m.requestOff(20000);
    p.apply(e2);
    CHECK(e2 == kEvMuteLow && !p.mute && p.stby);
    p.apply(m.tick(20259, Inputs{true, false}));
    CHECK(p.stby);
    p.apply(m.tick(20260, Inputs{true, false}));
    CHECK(!p.stby && p.ok);
    return 0;
}

static int testReadyTimerResets() {
    Machine m(cfg(true));
    Pins p;
    p.apply(m.requestOn(0, Inputs{true, false}));
    p.apply(m.tick(400, Inputs{true, false}));
    p.apply(m.tick(1000, Inputs{true, true}));   // відлік від 1000
    p.apply(m.tick(1100, Inputs{true, false}));  // тракт зник -> відлік скинуто
    p.apply(m.tick(1200, Inputs{true, true}));   // новий відлік від 1200
    p.apply(m.tick(1349, Inputs{true, true}));
    CHECK(!p.mute);
    p.apply(m.tick(1350, Inputs{true, true}));
    CHECK(p.mute && p.ok);
    // MUTE знято одноразово: подальші зникання тракту (пауза радіо, зміна входу) MUTE не опускають.
    p.apply(m.tick(1400, Inputs{true, false}));
    CHECK(p.mute);
    // Тракт так і не став готовим (радіо без Wi-Fi): MUTE лишається 0, busy() = false (без марного швидкого опитування).
    Machine m2(cfg(true));
    Pins p2;
    p2.apply(m2.requestOn(0, Inputs{true, false}));
    p2.apply(m2.tick(400, Inputs{true, false}));
    p2.apply(m2.tick(60000, Inputs{false, false}));
    CHECK(!p2.mute && p2.stby && !m2.busy() && m2.ready());
    return 0;
}

static int testCancelOffWhileStbyHigh() {
    // Повторне вмикання, поки STBY ще 1: без прогріву, MUTE знімається знову лише після trackReady + затримки.
    Machine m(cfg(true));
    Pins p;
    p.apply(m.requestOn(0, Inputs{true, false}));
    p.apply(m.tick(400, Inputs{true, true}));
    p.apply(m.tick(550, Inputs{true, true}));
    CHECK(p.mute);
    p.apply(m.muteNow(1000));
    p.apply(m.requestOff(1000));
    CHECK(!p.mute && p.stby);
    uint8_t ev = m.requestOn(1100, Inputs{true, true});  // STBY ще 1
    p.apply(ev);
    CHECK(ev == 0 && m.ready() && p.stby && !p.mute);
    p.apply(m.tick(1249, Inputs{true, true}));
    CHECK(!p.mute);
    p.apply(m.tick(1250, Inputs{true, true}));
    CHECK(p.mute && p.ok);
    return 0;
}

static int testForcedOffWithoutDigitalMute() {
    Machine m(cfg(true));
    Pins p;
    p.apply(m.requestOn(0, Inputs{true, false}));
    p.apply(m.tick(400, Inputs{true, false}));
    p.apply(m.requestOff(10000));
    p.apply(m.tick(10300, Inputs{false, false}));  // цифровий мют не підтверджено
    CHECK(p.stby);
    p.apply(m.tick(11499, Inputs{false, false}));
    CHECK(p.stby);
    uint8_t ev = m.tick(11500, Inputs{false, false});
    p.apply(ev);
    CHECK(!p.stby && (ev & kEvForcedOff) && p.ok);
    // Не вмикається, поки цифровий мют не підтверджено.
    Machine m2(cfg(true));
    CHECK(m2.requestOn(0, Inputs{false, false}) == 0 && !m2.stbyRun());
    CHECK((m2.tick(10, Inputs{true, false}) & kEvStbyOn) != 0);
    return 0;
}

static int testWrapAround() {
    const uint32_t t0 = 0xFFFFFF00u;  // до переходу ~256 мс
    Machine m(cfg(true));
    Pins p;
    p.apply(m.requestOn(t0, Inputs{true, false}));
    p.apply(m.tick(t0 + 400, Inputs{true, true}));   // перейшло через 0
    p.apply(m.tick(t0 + 549, Inputs{true, true}));
    CHECK(!p.mute);
    p.apply(m.tick(t0 + 550, Inputs{true, true}));
    CHECK(p.mute);
    p.apply(m.muteNow(t0 + 1000));
    p.apply(m.requestOff(t0 + 1000));
    p.apply(m.tick(t0 + 1259, Inputs{true, false}));
    CHECK(p.stby);
    p.apply(m.tick(t0 + 1260, Inputs{true, false}));
    CHECK(!p.stby && p.ok);
    return 0;
}

// muteEnabled == false: ТОЧНО стара логіка (STBY / ready / busy збігаються на кожному кроці), GPIO21-подій немає.
static int testIdenticalWhenMuteDisabled() {
    std::mt19937 rng(12345);
    for (int round = 0; round < 300; ++round) {
        Machine m(cfg(false));
        OldModel o;
        o.c = cfg(false);
        uint32_t now = (round % 3 == 0) ? 0xFFFFF000u : 1000u;
        bool hwMute = true;
        for (int step = 0; step < 400; ++step) {
            now += rng() % 120;
            hwMute = (rng() % 4) != 0 ? true : !hwMute;
            const Inputs in{hwMute, (rng() % 2) != 0};
            uint8_t ev = 0;
            switch (rng() % 4) {
                case 0: ev = m.requestOn(now, in); o.on(now, hwMute); break;
                case 1: ev = m.requestOff(now); o.off(now); break;
                case 2: ev = m.muteNow(now); break;  // у старій логіці такого кроку немає
                default: ev = m.tick(now, in); o.service(now, hwMute); break;
            }
            CHECK((ev & (kEvMuteLow | kEvMuteHigh)) == 0);
            CHECK(m.stbyRun() == o.run);
            CHECK(m.ready() == o.ready());
            CHECK(m.busy() == o.busy());
            CHECK(!m.muteReleased());
        }
    }
    return 0;
}

// Випадкові послідовності при muteEnabled == true: інваріанти на кожному записі піна.
static int testInvariantsRandom() {
    std::mt19937 rng(777);
    for (int round = 0; round < 600; ++round) {
        Machine m(cfg(true));
        Pins p;
        uint32_t now = (round % 3 == 0) ? 0xFFFFF800u : 5u;
        uint32_t readyFor = 0;  // скільки мс trackReady безперервно (для перевірки зняття MUTE)
        bool prevReady = false;
        for (int step = 0; step < 500; ++step) {
            const uint32_t dt = rng() % 90;
            now += dt;
            const bool ready = (rng() % 3) != 0;
            const Inputs in{(rng() % 5) != 0, ready};
            uint8_t ev = 0;
            switch (rng() % 5) {
                case 0: ev = m.requestOn(now, in); break;
                case 1: ev = m.requestOff(now); break;
                case 2: ev = m.muteNow(now); break;
                default: ev = m.tick(now, in); break;
            }
            readyFor = (ready && prevReady) ? readyFor + dt : 0;
            prevReady = ready;
            p.apply(ev);
            CHECK(p.ok);
            CHECK(p.stby == m.stbyRun());
            CHECK(p.mute == m.muteReleased());
            CHECK(!(p.mute && !p.stby));
            if (ev & kEvMuteHigh) {
                CHECK(m.wanted() && m.ready());  // лише коли підсилювач потрібен і прогрітий
            }
            if (!m.wanted() && !m.stbyRun()) CHECK(!p.mute);
        }
        (void)readyFor;
    }
    return 0;
}

int main() {
    if (testScenarioStandbyEntry()) return 1;
    if (testReadyTimerResets()) return 1;
    if (testCancelOffWhileStbyHigh()) return 1;
    if (testForcedOffWithoutDigitalMute()) return 1;
    if (testWrapAround()) return 1;
    if (testIdenticalWhenMuteDisabled()) return 1;
    if (testInvariantsRandom()) return 1;
    printf("OK: %d checks\n", g_checks);
    return 0;
}
