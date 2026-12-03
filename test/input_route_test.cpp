// ПК-тест [P6]. Із кореня проєкту:
//   g++ -std=c++17 -Wall -Wextra -I test/stubs -I src test/input_route_test.cpp src/core/input_route.cpp -o input_route_test
// (-I test/stubs ПЕРЕД -I src: підставляє заглушку config/defaults.h; у прошивці береться справжня.)
#include <stdint.h>
#include <stdio.h>

#include "config/inputs_config.h"
#include "core/input_route.h"

using namespace input_route;

static int g_checks = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)

static RelayState S(bool aux, bool player) { RelayState s; s.aux = aux; s.player = player; return s; }

int main() {
    // Стартовий стан = Computer: обидва реле вимкнені.
    CHECK(!kStartState.aux && !kStartState.player);

    // Окремі входи з усіх 4 початкових станів реле.
    for (int a = 0; a < 2; ++a) {
        for (int p = 0; p < 2; ++p) {
            const RelayState prev = S(a != 0, p != 0);
            RelayState out = S(true, true);

            CHECK(routeFor(inputs_cfg::kComputer, prev, out));
            CHECK(!out.aux && !out.player);

            CHECK(routeFor(inputs_cfg::kAux, prev, out));
            CHECK(out.aux && !out.player);

            CHECK(routeFor(inputs_cfg::kPlayer, prev, out));
            CHECK(out.player && out.aux == prev.aux);  // реле 1 не чіпаємо

            out = S(!prev.aux, !prev.player);
            CHECK(!routeFor(inputs_cfg::kRadio, prev, out));  // радіо: реле не чіпає, out = prev
            CHECK(sameState(out, prev));
        }
    }

    // Недійсні індекси: false, out = prev (без UB).
    const uint8_t bad[] = {4, 5, 7, 16, 100, 127, 128, 254, 255};
    for (unsigned i = 0; i < sizeof(bad); ++i) {
        for (int a = 0; a < 2; ++a) {
            for (int p = 0; p < 2; ++p) {
                const RelayState prev = S(a != 0, p != 0);
                RelayState out = S(!prev.aux, !prev.player);
                CHECK(!routeFor(bad[i], prev, out));
                CHECK(sameState(out, prev));
            }
        }
    }

    // 16 переходів «вхід p -> вхід n» зі старту (p застосовується першим). Очікування — вручну, незалежно від коду.
    // Стан після p: 0 -> {0,0}; 1 -> {0,0}; 2 -> {1,0}; 3 -> {0,1}.
    struct Case { uint8_t p, n; bool aux, player; };
    const Case table[16] = {
        {0, 0, false, false}, {0, 1, false, false}, {0, 2, true,  false}, {0, 3, false, true },
        {1, 0, false, false}, {1, 1, false, false}, {1, 2, true,  false}, {1, 3, false, true },
        {2, 0, true,  false}, {2, 1, false, false}, {2, 2, true,  false}, {2, 3, true,  true },  // Aux -> Player: реле 1 лишається
        {3, 0, false, true }, {3, 1, false, false}, {3, 2, true,  false}, {3, 3, false, true },
    };
    for (int i = 0; i < 16; ++i) {
        RelayState st = kStartState;
        RelayState nx;
        routeFor(table[i].p, st, nx);
        st = nx;
        routeFor(table[i].n, st, nx);
        CHECK(nx.aux == table[i].aux && nx.player == table[i].player);
    }

    // Послідовність Player -> Computer -> Aux -> Player.
    RelayState st = kStartState;
    RelayState nx;
    CHECK(routeFor(inputs_cfg::kPlayer, st, nx)); st = nx;
    CHECK(!st.aux && st.player);
    CHECK(routeFor(inputs_cfg::kComputer, st, nx)); st = nx;
    CHECK(!st.aux && !st.player);
    CHECK(routeFor(inputs_cfg::kAux, st, nx)); st = nx;
    CHECK(st.aux && !st.player);
    CHECK(routeFor(inputs_cfg::kPlayer, st, nx)); st = nx;
    CHECK(st.aux && st.player);   // Aux запамʼятовано під Player
    CHECK(routeFor(inputs_cfg::kComputer, st, nx)); st = nx;
    CHECK(!st.aux && !st.player);

    // Радіо в середині послідовності не змінює стан реле.
    st = S(true, true);
    CHECK(!routeFor(inputs_cfg::kRadio, st, nx));
    CHECK(sameState(nx, S(true, true)));

    // Конфіг: Плеєр іде через прохід, радіо — ні, поза діапазоном — ні.
    CHECK(!inputs_cfg::usesLinePath(0));
    CHECK(inputs_cfg::usesLinePath(1) && inputs_cfg::usesLinePath(2) && inputs_cfg::usesLinePath(3));
    CHECK(!inputs_cfg::usesLinePath(4) && !inputs_cfg::usesLinePath(255));

    printf("OK: %d checks\n", g_checks);
    return 0;
}
