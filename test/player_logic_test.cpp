// ПК-тест: g++ -std=c++17 -I src test/player_logic_test.cpp src/core/player_logic.cpp -o player_logic_test
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "core/player_logic.h"
using namespace player_logic;

static int g_checks = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main() {
    // Цикл джерел
    CHECK(nextSource(SrcId::Off) == SrcId::Sd);
    CHECK(nextSource(SrcId::Sd) == SrcId::Usb);
    CHECK(nextSource(SrcId::Usb) == SrcId::Bt);
    CHECK(nextSource(SrcId::Bt) == SrcId::Sd);
    SrcId s = SrcId::Off;
    SrcId seq[5];
    for (auto& x : seq) { s = nextSource(s); x = s; }
    CHECK(seq[0] == SrcId::Sd && seq[1] == SrcId::Usb && seq[2] == SrcId::Bt && seq[3] == SrcId::Sd && seq[4] == SrcId::Usb);

    // Відображення дій: лише на Player (3)
    for (uint8_t in = 0; in < 4; ++in) {
        const bool pl = (in == 3);
        CHECK((mapKey(Key::Left, in, 3) == Cmd::Prev) == pl);
        CHECK((mapKey(Key::Right, in, 3) == Cmd::Next) == pl);
        CHECK((mapKey(Key::Ok, in, 3) == Cmd::TogglePlayPause) == pl);
        if (!pl) {
            CHECK(mapKey(Key::Left, in, 3) == Cmd::None && mapKey(Key::Right, in, 3) == Cmd::None &&
                  mapKey(Key::Ok, in, 3) == Cmd::None);
        }
    }

    // Pause при виході: тільки з Player і лише Online
    CHECK(shouldPauseOnLeave(3, 0, true, 3, true));
    CHECK(shouldPauseOnLeave(3, 1, true, 3, true));
    CHECK(shouldPauseOnLeave(3, kNoInput, true, 3, true));    // standby
    CHECK(!shouldPauseOnLeave(3, 0, false, 3, true));          // Offline / Incompatible / Handshake
    CHECK(!shouldPauseOnLeave(0, 1, true, 3, true));           // не з Player
    CHECK(!shouldPauseOnLeave(0, 3, true, 3, true));           // вхід на Player — без autostart
    CHECK(!shouldPauseOnLeave(3, 3, true, 3, true));           // той самий вхід
    CHECK(!shouldPauseOnLeave(3, 0, true, 3, false));          // прапорець вимкнено

    // Лог без спаму
    uint32_t last = 0; bool ever = false;
    CHECK(allowLog(100, last, 5000, ever));
    CHECK(!allowLog(200, last, 5000, ever));
    CHECK(!allowLog(5099, last, 5000, ever));
    CHECK(allowLog(5100, last, 5000, ever));
    uint32_t l2 = 0; bool e2 = false;
    CHECK(allowLog(0, l2, 5000, e2));  // перший виклик навіть при now = 0
    uint32_t l3 = 4000000000u; bool e3 = true;
    CHECK(allowLog(10u, l3, 5000, e3));  // перехід через wrap millis()

    // UTF-8: обрізання по межі символу
    char b[8];
    CHECK(copyUtf8(b, sizeof b, "abc") == 3 && strcmp(b, "abc") == 0);
    CHECK(copyUtf8(b, sizeof b, "abcdefghij") == 7 && strcmp(b, "abcdefg") == 0);
    // "Привіт" — 12 байт, по 2 на літеру; cap 6 -> 5 байт місця = 2 літери (4 байти)
    CHECK(copyUtf8(b, 6, "Привіт") == 4 && strcmp(b, "Пр") == 0);
    CHECK(copyUtf8(b, 4, "Привіт") == 2 && strcmp(b, "П") == 0);   // 3 байти місця
    CHECK(copyUtf8(b, 8, "Привіт") == 6 && strcmp(b, "При") == 0);
    // 3-байтовий символ (€ = E2 82 AC) і 4-байтовий (😀)
    CHECK(copyUtf8(b, 4, "a\xE2\x82\xAC") == 1 && strcmp(b, "a") == 0);   // € не влазить
    CHECK(copyUtf8(b, 5, "a\xE2\x82\xAC") == 4);                          // влазить
    CHECK(copyUtf8(b, 4, "\xF0\x9F\x98\x80") == 0);                       // 4 байти не влазять у 3
    CHECK(copyUtf8(b, 5, "\xF0\x9F\x98\x80") == 4);
    // Обірваний вхід (без хвоста) відкидається
    CHECK(copyUtf8(b, 8, "ab\xD0") == 2 && strcmp(b, "ab") == 0);
    CHECK(copyUtf8(b, 8, "") == 0 && b[0] == '\0');
    CHECK(copyUtf8(b, 8, nullptr) == 0 && b[0] == '\0');
    // Хвіст dst обнулено (однакові байти для memcmp)
    memset(b, 'X', sizeof b);
    copyUtf8(b, sizeof b, "ab");
    CHECK(b[2] == 0 && b[7] == 0);
    CHECK(copyUtf8(nullptr, 4, "x") == 0);
    CHECK(copyUtf8(b, 0, "x") == 0);

    // Імʼя BT
    CHECK(strcmp(publishBtName(true, "Phone"), "Phone") == 0);
    CHECK(strcmp(publishBtName(false, "Phone"), "") == 0);
    CHECK(strcmp(publishBtName(true, nullptr), "") == 0);

    printf("OK: %d checks\n", g_checks);
    return 0;
}
