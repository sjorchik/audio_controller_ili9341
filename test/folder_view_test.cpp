// [P17c2] ПК-тест політики курсора й лічильника режиму «за папками».
// g++ -std=c++17 -Wall -Wextra -Isrc test/folder_view_test.cpp src/core/folder_view.cpp src/core/folder_nav.cpp -o folder_view_test

#include <stdio.h>
#include <string.h>

#include "core/folder_view.h"

using namespace folder_nav;

static int s_checks = 0;
static int s_fails = 0;
#define CHECK(x)                                             \
    do {                                                     \
        ++s_checks;                                          \
        if (!(x)) {                                          \
            ++s_fails;                                       \
            printf("FAIL line %d: %s\n", __LINE__, #x);      \
        }                                                    \
    } while (0)

static FolderContent s_c;

static void make(uint16_t subs, uint16_t files) {
    s_c = FolderContent();
    s_c.subCount = subs;
    for (uint16_t i = 0; i < subs; ++i) s_c.sub[i] = static_cast<uint16_t>(i + 5);
    s_c.fileCount = files;
}

static bool counter(bool atRoot, uint16_t sel, bool trunc, const char* expected) {
    char buf[24];
    folder_view::formatCounter(s_c, atRoot, sel, trunc, buf, sizeof(buf));
    return strcmp(buf, expected) == 0;
}

int main() {
    make(2, 3);  // «..», 2 папки, 3 файли
    CHECK(counter(false, 0, false, "0/5"));    // на «..»
    CHECK(counter(false, 1, false, "1/5"));    // перша папка
    CHECK(counter(false, 3, false, "3/5"));    // перший файл
    CHECK(counter(false, 5, true, "5/5*"));
    CHECK(counter(true, 0, false, "1/5"));     // корінь без «..»
    CHECK(counter(true, 4, false, "5/5"));
    CHECK(folder_view::selectableRows(s_c, false) == 6);
    CHECK(folder_view::selectableRows(s_c, true) == 5);
    CHECK(folder_view::enterCursor(s_c, false) == 1);
    CHECK(folder_view::enterCursor(s_c, true) == 0);
    CHECK(folder_view::clampCursor(s_c, false, 99) == 5);

    UpResult up = {true, 6, 0};                // вийшли з другої підпапки
    CHECK(folder_view::upCursor(s_c, false, up) == 2);
    CHECK(folder_view::upCursor(s_c, true, up) == 1);
    up.left = 99;                              // папки вже немає
    up.cursor = 40;
    CHECK(folder_view::upCursor(s_c, false, up) == 5);

    make(0, 0);  // порожня папка
    CHECK(counter(false, 0, false, "0/0"));
    CHECK(folder_view::selectableRows(s_c, false) == 1);
    CHECK(folder_view::selectableRows(s_c, true) == 0);
    CHECK(folder_view::enterCursor(s_c, false) == 0);
    CHECK(folder_view::clampCursor(s_c, false, 1) == 0);

    printf("folder_view_test: %d checks, %d failed\n", s_checks, s_fails);
    return s_fails == 0 ? 0 : 1;
}
