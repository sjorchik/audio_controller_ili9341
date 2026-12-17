// ПК-тест: g++ -std=c++17 -I src test/button_logic_test.cpp -o button_logic_test
#include <stdio.h>

#include "input/button_logic.h"
using namespace button_logic;

static int g_checks = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main() {
    // Довге поверх повторів: лише з прапорцем, з порога, один раз
    CHECK(!longDuringRepeat(true, false, 799, 800));
    CHECK(longDuringRepeat(true, false, 800, 800));
    CHECK(!longDuringRepeat(true, true, 2000, 800));
    CHECK(!longDuringRepeat(false, false, 2000, 800));

    // Відпускання
    CHECK(onRelease(true, false, false) == Release::Short);
    CHECK(onRelease(false, false, false) == Release::Short);
    CHECK(onRelease(true, false, true) == Release::LateShort);  // між повтором і порогом
    CHECK(onRelease(false, false, true) == Release::None);      // LEFT / RIGHT — як було
    CHECK(onRelease(true, true, true) == Release::None);        // після довгого
    CHECK(onRelease(false, true, false) == Release::None);      // OK після довгого

    printf("OK: %d checks\n", g_checks);
    return 0;
}
