// [P17c3] Тест чистої логіки синхронізації зі SCOPE (core/folder_view.h, лише inline-частина).
// Збірка: g++ -std=c++17 -Wall -Wextra -Wpedantic -I src test/folder_view_scope_test.cpp -o /tmp/fv_scope && /tmp/fv_scope
#include <stdio.h>

#include "core/folder_view.h"

static int g_fail = 0;
static int g_checks = 0;
#define CHECK(c)                                                          \
    do {                                                                  \
        ++g_checks;                                                       \
        if (!(c)) {                                                       \
            ++g_fail;                                                     \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);           \
        }                                                                 \
    } while (0)

using namespace folder_view;

int main() {
    // Режим за scope: 0, 1, невідомий (значення scopeFolder при scopeKnown = false ігнорується).
    CHECK(modeForScope(true, false) == ListMode::All);
    CHECK(modeForScope(true, true) == ListMode::Folders);
    CHECK(modeForScope(false, false) == ListMode::All);
    CHECK(modeForScope(false, true) == ListMode::All);

    // Потрібне перемикання екрана.
    CHECK(!needsSwitch(false, ListMode::All));
    CHECK(needsSwitch(false, ListMode::Folders));
    CHECK(needsSwitch(true, ListMode::All));
    CHECK(!needsSwitch(true, ListMode::Folders));

    // RIGHT: протилежне поточному scope; невідомий вважається 0 -> шлемо 1.
    CHECK(nextScopeFolder(true, false) == true);
    CHECK(nextScopeFolder(true, true) == false);
    CHECK(nextScopeFolder(false, false) == true);
    CHECK(nextScopeFolder(false, true) == true);

    // BACK / MENU: усі комбінації.
    CHECK(backAction(false, true) == BackAction::Close);    // «усі файли» (atRoot для них не значущий)
    CHECK(backAction(false, false) == BackAction::Close);
    CHECK(backAction(true, true) == BackAction::Close);     // «за папками», корінь
    CHECK(backAction(true, false) == BackAction::Up);       // «за папками», підпапка

    // Трек для openAtTrack: у межах / поза межами / невідомий / порожній кеш.
    CHECK(openTrack(0, 10) == 0);
    CHECK(openTrack(9, 10) == 9);
    CHECK(openTrack(10, 10) == folder_nav::kNone);
    CHECK(openTrack(-1, 10) == folder_nav::kNone);
    CHECK(openTrack(0, 0) == folder_nav::kNone);
    CHECK(openTrack(65534, 65535) == 65534);

    // Послідовність: scope 1 -> екран у папках; RIGHT шле 0; після підтвердження екран «усі файли».
    bool screen = false;
    CHECK(needsSwitch(screen, modeForScope(true, true)));
    screen = true;
    const bool send = nextScopeFolder(true, true);
    CHECK(send == false);
    CHECK(needsSwitch(screen, modeForScope(true, send)));   // модуль підтвердив -> екран перемикається
    screen = false;
    CHECK(!needsSwitch(screen, modeForScope(true, send)));  // без флапу

    printf("folder_view_scope_test: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail == 0 ? 0 : 1;
}
