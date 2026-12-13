// ПК-тест P13a: g++ -std=c++17 -I src test/module_sleep_test.cpp src/core/module_sleep_logic.cpp -o module_sleep_test
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/module_sleep_logic.h"

using namespace module_sleep;
using media_proto::PlayState;
using media_proto::Source;

static int g_checks = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)

static const Config kCfg = {5000, 0, 3000, 60000};

struct Sim {
    State st;
    uint8_t last = 0;
    uint32_t now = 1000;
    bool online = true, onPlayer = false, standby = false, autostart = true;
    Source src = Source::Off;
    PlayState play = PlayState::Idle;
    bool sendOk = true;
    Sim() { init(st); }
    // Один тік: повертає дію (з застосуванням до «моделі» last і noteSent).
    Result tick() {
        Inputs in;
        in.nowMs = now; in.online = online; in.onPlayer = onPlayer; in.standby = standby;
        in.mirrorSrc = src; in.mirrorPlay = play; in.lastSrc = last;
        Result r = step(st, in, kCfg);
        if (r.saveLast) last = r.newLast;
        if (r.action != Action::None) noteSent(st, r.action, sendOk, now, autostart);
        return r;
    }
    Result advance(uint32_t ms) { now += ms; return tick(); }
};

int main() {
    // Коди джерел
    CHECK(codeFromSource(Source::Off) == 0 && codeFromSource(Source::Sd) == 1 && codeFromSource(Source::Usb) == 2 && codeFromSource(Source::Bt) == 3);
    CHECK(sourceFromCode(0) == Source::Off && sourceFromCode(1) == Source::Sd && sourceFromCode(2) == Source::Usb && sourceFromCode(3) == Source::Bt);
    CHECK(sourceFromCode(9) == Source::Off);

    // 1. Холодний старт у standby: модуль сам заграв (старий AUTOSTART = 1) -> SRC,off одразу; джерело запамʼятовано
    {
        Sim s; s.standby = true; s.onPlayer = false; s.src = Source::Usb; s.play = PlayState::Play;
        Result r = s.tick();
        CHECK(r.saveLast && r.newLast == 2);
        CHECK(r.action == Action::SrcOff && r.src == Source::Off);   // kSleepOnStandbyMs = 0
        s.advance(200);                                              // дзеркало ще показує usb: не повторювати до kOffRetryMs
        CHECK(s.tick().action == Action::None);
        CHECK(s.advance(3000).action == Action::SrcOff);             // повтор, бо src не змінився
        s.src = Source::Off; s.play = PlayState::Idle;
        CHECK(s.advance(200).action == Action::None);
        CHECK(s.last == 2);                                          // off памʼять не стирає
    }

    // 2. Вхід на Player зі сну: рівно одне SRC,<останнє>; повторів немає, поки src = off і візит триває
    {
        Sim s; s.last = 1; s.onPlayer = true; s.src = Source::Off;
        Result r = s.tick();
        CHECK(r.action == Action::SrcWake && r.src == Source::Sd);
        for (int i = 0; i < 20; ++i) CHECK(s.advance(200).action == Action::None);   // дзеркало ще off — одне SRC
        s.src = Source::Sd; s.play = PlayState::Scan;
        CHECK(s.advance(200).action == Action::None);
        s.play = PlayState::Play;
        CHECK(s.advance(200).action == Action::None);               // автозапуск S3 увімкнено: пауза не потрібна
        CHECK(s.last == 1);
    }

    // 3. Порожня памʼять: нічого не будимо
    {
        Sim s; s.last = 0; s.onPlayer = true; s.src = Source::Off;
        CHECK(s.tick().action == Action::None);
        CHECK(s.advance(10000).action == Action::None);
    }

    // 4. Вихід з Player: сон лише після kSleepDelayMs; швидке повернення — без сну й без пробудження
    {
        Sim s; s.last = 3; s.onPlayer = true; s.src = Source::Bt; s.play = PlayState::Play;
        CHECK(s.tick().action == Action::None);
        s.onPlayer = false;
        CHECK(s.tick().action == Action::None);
        CHECK(s.advance(4999).action == Action::None);
        s.onPlayer = true;                                           // повернулись у межах 5 с
        CHECK(s.advance(10).action == Action::None);
        CHECK(s.advance(20000).action == Action::None);              // на Player сон не шлеться
        s.onPlayer = false;
        s.advance(0);
        CHECK(s.advance(4999).action == Action::None);
        Result r = s.advance(1);
        CHECK(r.action == Action::SrcOff);
        s.src = Source::Off; s.play = PlayState::Idle;
        s.advance(500);
        s.onPlayer = true;                                           // повернення після сну: одне SRC,bt
        Result w = s.tick();
        CHECK(w.action == Action::SrcWake && w.src == Source::Bt);
        CHECK(s.advance(200).action == Action::None);
    }

    // 5. Standby з Player (після arm на іншому вході): сон негайно, не чекаючи 5 с
    {
        Sim s; s.last = 1; s.src = Source::Sd; s.play = PlayState::Pause; s.onPlayer = false;
        CHECK(s.tick().action == Action::None);                      // armed, чекаємо 5 с
        s.advance(1000);
        s.standby = true;
        CHECK(s.tick().action == Action::SrcOff);
    }

    // 6. Автозапуск S3 вимкнено: після пробудження ОДИН PAUSE, коли модуль у play
    {
        Sim s; s.autostart = false; s.last = 2; s.onPlayer = true; s.src = Source::Off;
        CHECK(s.tick().action == Action::SrcWake);
        s.src = Source::Usb; s.play = PlayState::Scan;
        CHECK(s.advance(2000).action == Action::None);               // скан: PAUSE дав би bad_state
        s.play = PlayState::Play;
        CHECK(s.advance(200).action == Action::Pause);
        CHECK(s.advance(200).action == Action::None);                // одноразово
        s.play = PlayState::Pause;
        CHECK(s.advance(200).action == Action::None);
        s.play = PlayState::Play;                                    // користувач сам натиснув play — не чіпати
        CHECK(s.advance(200).action == Action::None);
    }
    // 6b. Вікно PAUSE минуло
    {
        Sim s; s.autostart = false; s.last = 1; s.onPlayer = true; s.src = Source::Off;
        CHECK(s.tick().action == Action::SrcWake);
        s.src = Source::Sd; s.play = PlayState::Scan;
        CHECK(s.advance(61000).action == Action::None);
        s.play = PlayState::Play;
        CHECK(s.advance(200).action == Action::None);
    }
    // 6c. Звичайний візит на Player при src != off (без пробудження) PAUSE не шле, навіть якщо автозапуск вимкнено
    {
        Sim s; s.autostart = false; s.last = 1; s.onPlayer = true; s.src = Source::Sd; s.play = PlayState::Play;
        CHECK(s.tick().action == Action::None);
        CHECK(s.advance(5000).action == Action::None);
    }

    // 7. Команду не поставлено в чергу -> пробудження повторюється, поки не пройде
    {
        Sim s; s.last = 1; s.onPlayer = true; s.src = Source::Off; s.sendOk = false;
        CHECK(s.tick().action == Action::SrcWake);
        CHECK(s.advance(200).action == Action::SrcWake);
        s.sendOk = true;
        CHECK(s.advance(200).action == Action::SrcWake);
        CHECK(s.advance(200).action == Action::None);
    }

    // 8. Лінк не Online: жодних дій; після повернення рішення виводиться з дзеркала знову
    {
        Sim s; s.last = 1; s.onPlayer = true; s.src = Source::Off;
        CHECK(s.tick().action == Action::SrcWake);
        s.online = false;
        CHECK(s.advance(500).action == Action::None);
        s.online = true;                                             // модуль перезавантажився, src = off: нове пробудження
        CHECK(s.advance(500).action == Action::SrcWake);
        s.online = false; s.onPlayer = false; s.src = Source::Sd;
        CHECK(s.advance(10000).action == Action::None);
        s.online = true;
        CHECK(s.tick().action == Action::None);                      // arm заново
        CHECK(s.advance(5000).action == Action::SrcOff);
    }

    // 9. Памʼять «останнього джерела»: оновлюється при зміні, лише sd/usb/bt
    {
        Sim s; s.onPlayer = true; s.src = Source::Sd; s.play = PlayState::Play;
        Result r = s.tick();
        CHECK(r.saveLast && r.newLast == 1 && s.last == 1);
        CHECK(!s.advance(200).saveLast);
        s.src = Source::Bt;
        r = s.advance(200);
        CHECK(r.saveLast && r.newLast == 3);
        s.src = Source::Off;
        CHECK(!s.advance(200).saveLast && s.last == 3);
    }

    // 10. Інваріанти на випадкових сценаріях
    {
        srand(13);
        for (int iter = 0; iter < 400; ++iter) {
            Sim s; s.last = static_cast<uint8_t>(rand() % 4);
            bool inVisit = false; int wakes = 0; bool wokeNoAuto = false;
            for (int t = 0; t < 400; ++t) {
                const int ev = rand() % 12;
                if (ev == 0) s.onPlayer = !s.onPlayer;
                if (ev == 1) s.standby = !s.standby;
                if (ev == 2) s.online = (rand() % 5) != 0;
                if (ev == 3) s.src = static_cast<Source>(rand() % 4);
                if (ev == 4) s.play = static_cast<PlayState>(rand() % 5);
                if (ev == 5) s.autostart = !s.autostart;
                s.sendOk = (rand() % 6) != 0;
                if (s.standby) s.onPlayer = false;                   // onPlayer означає «Player І не standby»
                const bool wasVisit = inVisit;
                inVisit = s.online && s.onPlayer;
                if (!inVisit) wakes = 0;
                (void)wasVisit;
                Result r = s.advance(static_cast<uint32_t>(rand() % 1500));
                if (s.onPlayer && s.online) CHECK(r.action != Action::SrcOff);          // сон ніколи на Player
                if (r.action == Action::SrcWake) {
                    CHECK(s.onPlayer && s.src == Source::Off && r.src != Source::Off);   // будимо лише з off на Player
                    if (s.sendOk) { ++wakes; wokeNoAuto = !s.autostart; }
                    CHECK(wakes <= 1);                                                   // рівно одне за візит
                }
                if (r.action == Action::SrcOff) CHECK(!s.onPlayer && s.src != Source::Off);
                if (r.action == Action::Pause) CHECK(s.onPlayer && s.play == PlayState::Play && wokeNoAuto);   // лише після пробудження з autostart = false
                if (!s.online) CHECK(r.action == Action::None);
            }
        }
    }

    printf("module_sleep_test: %d checks OK\n", g_checks);
    return 0;
}
